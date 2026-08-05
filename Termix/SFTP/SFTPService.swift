import Citadel
import Crypto
import Foundation
import NIOCore
import NIOSSH

/// Accès SFTP à un hôte, par Citadel — spike tranché le 2026-08-05.
///
/// Une connexion par service, ouverte à la première opération et gardée ensuite : ré-authentifier à
/// chaque listage serait insupportable sur une clé à passphrase.
///
/// Ce que Citadel ne sait pas faire, le service le dit au lieu de le découvrir en échouant : clé
/// tenue par l'agent ou une YubiKey, clé ECDSA, `ProxyCommand`.
actor SFTPService {
    struct Entry: Sendable, Hashable, Identifiable {
        var name: String
        var path: String
        var size: UInt64
        /// Mode complet, type de fichier compris, tel que le rend le serveur.
        var permissions: UInt32
        var modified: Date?

        var id: String { path }
        var isDirectory: Bool { permissions & UInt32(S_IFMT) == UInt32(S_IFDIR) }
        var isSymlink: Bool { permissions & UInt32(S_IFMT) == UInt32(S_IFLNK) }
        var isHidden: Bool { name.hasPrefix(".") }
    }

    enum ServiceError: Error, Equatable, CustomStringConvertible {
        case noKeyFile([String])
        case unreadableKey(String)
        case passphraseRequired(keyPath: String)
        case proxyCommandUnsupported
        case unknownHost(String)
        case connection(String)
        case operation(String)

        var description: String {
            switch self {
            case .noKeyFile:
                "aucune clé privée lisible pour cet hôte : le SFTP a besoin d'un fichier de clé, "
                    + "l'agent et les clés matérielles ne lui suffisent pas"
            case let .unreadableKey(reason):
                "clé inutilisable pour le SFTP : \(reason)"
            case .passphraseRequired:
                "cette clé est protégée par une passphrase"
            case .proxyCommandUnsupported:
                "cet hôte se joint par un ProxyCommand, que le SFTP ne sait pas emprunter"
            case let .unknownHost(name):
                "la clé de « \(name) » n'est pas dans known_hosts : ouvrez d'abord une session "
                    + "terminal vers cet hôte"
            case let .connection(reason):
                "connexion SFTP impossible : \(reason)"
            case let .operation(reason):
                reason
            }
        }
    }

    let host: TermixHost
    private let resolve: @Sendable (UUID) -> TermixHost?
    private let home: String
    /// Demande une passphrase à l'utilisateur. Sans lui, une clé chiffrée absente du trousseau est
    /// une impasse — c'est le cas des tests et de la sonde.
    private let askPassphrase: (@Sendable (String) async -> String?)?

    /// `SFTPClient` est `Sendable`, pas `SSHClient` : ce dernier ne sort jamais de la tâche qui le
    /// crée, laquelle vit tant que le flux de maintien n'est pas fermé.
    private var sftp: SFTPClient?
    private var owner: Task<Void, Never>?
    private var keepAlive: AsyncStream<Never>.Continuation?

    /// - Parameter resolve: donne un hôte par identifiant, pour suivre la chaîne de rebonds — même
    ///   contrat que `SSHCommandBuilder`.
    init(
        host: TermixHost,
        home: String = FileManager.default.homeDirectoryForCurrentUser.path,
        askPassphrase: (@Sendable (String) async -> String?)? = nil,
        resolve: @escaping @Sendable (UUID) -> TermixHost?
    ) {
        self.host = host
        self.home = home
        self.askPassphrase = askPassphrase
        self.resolve = resolve
    }

    // MARK: - Opérations

    func realPath(_ path: String) async throws(ServiceError) -> String {
        let sftp = try await connected()
        do {
            return try await sftp.getRealPath(atPath: path)
        } catch {
            throw .operation("chemin introuvable : \(path)")
        }
    }

    func listDirectory(_ path: String) async throws(ServiceError) -> [Entry] {
        let sftp = try await connected()
        let listings: [SFTPMessage.Name]
        do {
            listings = try await sftp.listDirectory(atPath: path)
        } catch {
            throw .operation("« \(path) » : \(readable(error))")
        }

        let directory = path.hasSuffix("/") ? String(path.dropLast()) : path
        return listings
            .flatMap(\.components)
            .filter { $0.filename != "." && $0.filename != ".." }
            .map { component in
                Entry(
                    name: component.filename,
                    path: "\(directory)/\(component.filename)",
                    size: component.attributes.size ?? 0,
                    permissions: component.attributes.permissions ?? 0,
                    modified: component.attributes.accessModificationTime?.modificationTime
                )
            }
            .sorted { left, right in
                left.isDirectory == right.isDirectory
                    ? left.name.localizedStandardCompare(right.name) == .orderedAscending
                    : left.isDirectory
            }
    }

    /// Taille et date d'un fichier distant — de quoi détecter qu'il a bougé sous nos pieds.
    func attributes(at path: String) async throws(ServiceError) -> Entry {
        let sftp = try await connected()
        do {
            let attributes = try await sftp.getAttributes(at: path)
            return Entry(
                name: (path as NSString).lastPathComponent,
                path: path,
                size: attributes.size ?? 0,
                permissions: attributes.permissions ?? 0,
                modified: attributes.accessModificationTime?.modificationTime
            )
        } catch {
            throw .operation("« \(path) » : \(readable(error))")
        }
    }

    func read(_ path: String) async throws(ServiceError) -> Data {
        let sftp = try await connected()
        do {
            return try await sftp.withFile(filePath: path, flags: .read) { file in
                var buffer = try await file.readAll()
                return buffer.readData(length: buffer.readableBytes) ?? Data()
            }
        } catch {
            throw .operation("lecture de « \(path) » : \(readable(error))")
        }
    }

    func write(_ data: Data, to path: String) async throws(ServiceError) {
        let sftp = try await connected()
        do {
            try await sftp.withFile(
                filePath: path, flags: [.write, .create, .truncate]
            ) { file in
                try await file.write(ByteBuffer(data: data))
            }
        } catch {
            throw .operation("écriture de « \(path) » : \(readable(error))")
        }
    }

    /// Un transfert avance par morceaux pour deux raisons : la progression, et le fait qu'un
    /// fichier de plusieurs gigaoctets ne tient pas en mémoire.
    static let chunkSize = 32 * 1024

    func upload(
        from localPath: String,
        to remotePath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        let sftp = try await connected()
        guard let handle = FileHandle(forReadingAtPath: localPath) else {
            throw .operation("« \(localPath) » est illisible")
        }
        defer { try? handle.close() }
        let attributes = try? FileManager.default.attributesOfItem(atPath: localPath)
        let total = (attributes?[.size] as? NSNumber)?.uint64Value ?? 0

        do {
            try await sftp.withFile(
                filePath: remotePath, flags: [.write, .create, .truncate]
            ) { file in
                var offset: UInt64 = 0
                while true {
                    try Task.checkCancellation()
                    guard let chunk = try handle.read(upToCount: Self.chunkSize), !chunk.isEmpty
                    else { break }
                    try await file.write(ByteBuffer(data: chunk), at: offset)
                    offset += UInt64(chunk.count)
                    progress(Double(offset) / Double(max(total, 1)))
                }
            }
        } catch is CancellationError {
            // Le fichier distant reste tronqué : c'est visible, et le dire vaut mieux que de
            // laisser croire à un transfert complet.
            throw .operation("transfert annulé : « \(remotePath) » est incomplet")
        } catch {
            throw .operation("envoi de « \(remotePath) » : \(readable(error))")
        }
        progress(1)
    }

    func download(
        from remotePath: String,
        to localPath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        let sftp = try await connected()
        guard FileManager.default.createFile(atPath: localPath, contents: nil) else {
            throw .operation("« \(localPath) » n'a pas pu être créé")
        }
        guard let handle = FileHandle(forWritingAtPath: localPath) else {
            throw .operation("« \(localPath) » n'a pas pu être ouvert")
        }
        defer { try? handle.close() }

        do {
            try await sftp.withFile(filePath: remotePath, flags: .read) { file in
                let total = try await file.readAttributes().size ?? 0
                var offset: UInt64 = 0
                while true {
                    try Task.checkCancellation()
                    var chunk = try await file.read(
                        from: offset, length: UInt32(Self.chunkSize)
                    )
                    guard let data = chunk.readData(length: chunk.readableBytes), !data.isEmpty
                    else { break }
                    try handle.write(contentsOf: data)
                    offset += UInt64(data.count)
                    progress(Double(offset) / Double(max(total, 1)))
                    if offset >= total { break }
                }
            }
        } catch is CancellationError {
            try? FileManager.default.removeItem(atPath: localPath)
            throw .operation("transfert annulé")
        } catch {
            try? FileManager.default.removeItem(atPath: localPath)
            throw .operation("réception de « \(remotePath) » : \(readable(error))")
        }
        progress(1)
    }

    /// Envoie un dossier avec son contenu. Les dossiers déjà présents ne sont pas une erreur.
    func uploadDirectory(
        from localPath: String,
        to remotePath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        let manager = FileManager.default
        let files = Self.walk(localPath)
        try? await createDirectory(remotePath)

        for (index, relative) in files.enumerated() {
            if Task.isCancelled { throw .operation("envoi annulé") }
            let source = "\(localPath)/\(relative)"
            let target = "\(remotePath)/\(relative)"
            var isDirectory: ObjCBool = false
            guard manager.fileExists(atPath: source, isDirectory: &isDirectory) else { continue }

            if isDirectory.boolValue {
                try? await createDirectory(target)
            } else {
                let done = Double(index) / Double(max(files.count, 1))
                let step = 1 / Double(max(files.count, 1))
                try await upload(from: source, to: target) { fraction in
                    progress(done + fraction * step)
                }
            }
        }
        progress(1)
    }

    /// Chemins relatifs d'une arborescence locale, dossiers compris, parents avant enfants.
    private nonisolated static func walk(_ root: String) -> [String] {
        guard let enumerator = FileManager.default.enumerator(
            at: URL(filePath: root), includingPropertiesForKeys: nil
        ) else { return [] }
        let prefix = root.hasSuffix("/") ? root : root + "/"
        return enumerator
            .compactMap { $0 as? URL }
            .map { $0.path.replacingOccurrences(of: prefix, with: "") }
            .sorted { $0.count < $1.count }
    }

    func createDirectory(_ path: String) async throws(ServiceError) {
        let sftp = try await connected()
        do {
            try await sftp.createDirectory(atPath: path)
        } catch {
            throw .operation("création de « \(path) » : \(readable(error))")
        }
    }

    func rename(from: String, to: String) async throws(ServiceError) {
        let sftp = try await connected()
        do {
            try await sftp.rename(at: from, to: to)
        } catch {
            throw .operation("renommage de « \(from) » : \(readable(error))")
        }
    }

    func remove(_ entry: Entry) async throws(ServiceError) {
        let sftp = try await connected()
        do {
            if entry.isDirectory {
                try await sftp.rmdir(at: entry.path)
            } else {
                try await sftp.remove(at: entry.path)
            }
        } catch {
            throw .operation("suppression de « \(entry.path) » : \(readable(error))")
        }
    }

    func setPermissions(_ mode: UInt32, at path: String) async throws(ServiceError) {
        let sftp = try await connected()
        var attributes = SFTPFileAttributes()
        attributes.permissions = mode
        do {
            try await sftp.setAttributes(at: path, to: attributes)
        } catch {
            throw .operation("droits de « \(path) » : \(readable(error))")
        }
    }

    func disconnect() {
        keepAlive?.finish()
        keepAlive = nil
        owner = nil
        sftp = nil
    }

    // MARK: - Connexion

    private func connected() async throws(ServiceError) -> SFTPClient {
        if let sftp, sftp.isActive { return sftp }
        disconnect()

        var chain = try jumpChain()
        chain.append(host)
        var route: [SSHClientSettings] = []
        var attempted: [String] = []
        for hop in chain {
            let credential = try await credential(for: hop)
            attempted.append("\(hop.name) : \(credential.description)")
            route.append(try settings(for: hop, credential: credential, keys: await hostKeys(for: hop)))
        }

        let (lifetime, keepAlive) = AsyncStream<Never>.makeStream()
        let opened: Result<SFTPClient, ConnectionFailure> = await withCheckedContinuation { start in
            owner = Task {
                var client: SSHClient?
                do {
                    for settings in route {
                        client = if let previous = client {
                            try await previous.jump(to: settings)
                        } else {
                            try await SSHClient.connect(to: settings)
                        }
                    }
                    guard let client else { throw ConnectionFailure(reason: "aucun hôte à joindre") }
                    let sftp = try await client.openSFTP()
                    start.resume(returning: .success(sftp))

                    for await _ in lifetime {}
                    try? await sftp.close()
                } catch {
                    start.resume(returning: .failure(ConnectionFailure(reason: readable(error))))
                }
                try? await client?.close()
            }
        }

        switch opened {
        case let .success(sftp):
            self.sftp = sftp
            self.keepAlive = keepAlive
            return sftp
        case let .failure(failure):
            keepAlive.finish()
            owner = nil
            throw .connection("\(failure.reason) — essayé avec \(attempted.joined(separator: ", "))")
        }
    }

    private struct ConnectionFailure: Error, Sendable {
        var reason: String
    }

    /// Rebonds dans l'ordre de traversée, comme le `-J` de `SSHCommandBuilder`.
    private func jumpChain() throws(ServiceError) -> [TermixHost] {
        var chain: [TermixHost] = []
        var visited: Set<UUID> = [host.id]
        var next = host.proxyJumpID

        while let identifier = next {
            guard let hop = resolve(identifier) else {
                throw .connection("l'hôte de rebond n'existe plus")
            }
            guard visited.insert(identifier).inserted,
                  chain.count < SSHCommandBuilder.maximumJumpDepth
            else { throw .connection("les rebonds tournent en rond") }
            chain.append(hop)
            next = hop.proxyJumpID
        }
        return chain
    }

    private func hostKeys(for hop: TermixHost) async throws(ServiceError) -> [NIOSSHPublicKey] {
        let port = hop.port ?? 22
        let keys: [String]
        do {
            keys = try await KnownHosts.keys(host: hop.hostName, port: port)
        } catch {
            throw switch error {
            case let .unknownHost(name): ServiceError.unknownHost(name)
            case let .lookupFailed(reason): ServiceError.connection(reason)
            }
        }

        let trusted = keys.compactMap { try? NIOSSHPublicKey(openSSHPublicKey: $0) }
        guard !trusted.isEmpty else {
            throw .unknownHost(KnownHosts.lookupName(host: hop.hostName, port: port))
        }
        return trusted
    }

    private func settings(
        for hop: TermixHost,
        credential: Credential,
        keys: [NIOSSHPublicKey]
    ) throws(ServiceError) -> SSHClientSettings {
        SSHClientSettings(
            host: hop.hostName,
            port: hop.port ?? 22,
            authenticationMethod: { credential.method() },
            hostKeyValidator: .trustedKeys(Set(keys))
        )
    }

    /// Ingrédients d'authentification, tous `Sendable` : `SSHAuthenticationMethod` ne l'est pas, et
    /// `SSHClientSettings` veut une fermeture `@Sendable`. La clé est relue au moment de la
    /// connexion, à partir d'un texte déjà validé ici.
    private struct Credential: Sendable {
        enum Kind: Sendable {
            case ed25519
            case rsa
        }

        var kind: Kind
        var user: String
        var keyPath: String
        var keyText: String
        var passphrase: String?

        func method() -> SSHAuthenticationMethod {
            let decryptionKey = passphrase.map { Data($0.utf8) }
            switch kind {
            case .ed25519:
                if let key = try? Curve25519.Signing.PrivateKey(
                    sshEd25519: keyText, decryptionKey: decryptionKey
                ) {
                    return .ed25519(username: user, privateKey: key)
                }
            case .rsa:
                if let key = try? Insecure.RSA.PrivateKey(
                    sshRsa: keyText, decryptionKey: decryptionKey
                ) {
                    return .rsa(username: user, privateKey: key)
                }
            }
            // Inatteignable : le même texte vient d'être relu avec succès par `credential(for:)`.
            return .passwordBased(username: user, password: "")
        }

        var description: String {
            "\((keyPath as NSString).abbreviatingWithTildeInPath) pour l'utilisateur « \(user) »"
        }
    }

    private func credential(for hop: TermixHost) async throws(ServiceError) -> Credential {
        let candidates = PrivateKeyFile.candidates(for: hop, home: home)
        guard let path = candidates.first(where: { FileManager.default.fileExists(atPath: $0) }),
              let text = try? String(contentsOfFile: path, encoding: .utf8)
        else { throw .noKeyFile(candidates) }

        let description: PrivateKeyFile.Description
        do {
            description = try PrivateKeyFile.describe(text)
        } catch {
            throw .unreadableKey(String(describing: error))
        }

        let user = hop.user ?? NSUserName()
        guard description.isEncrypted else {
            return try Self.credential(
                type: description, user: user, path: path, key: text, passphrase: nil
            )
        }

        let account = Keychain.passphraseAccount(forKeyAt: path)
        if let stored = try? Keychain.secret(for: account), !stored.isEmpty,
           let credential = try? Self.credential(
               type: description, user: user, path: path, key: text, passphrase: stored
           ) {
            return credential
        }
        // Absente, ou fausse : dans les deux cas la mémorisée ne vaut plus rien.
        try? Keychain.remove(account)

        guard let askPassphrase, let entered = await askPassphrase(path) else {
            throw .passphraseRequired(keyPath: path)
        }
        return try Self.credential(
            type: description, user: user, path: path, key: text, passphrase: entered
        )
    }

    private static func credential(
        type description: PrivateKeyFile.Description,
        user: String,
        path: String,
        key: String,
        passphrase: String?
    ) throws(ServiceError) -> Credential {
        let decryptionKey = passphrase.map { Data($0.utf8) }
        do {
            switch description.type {
            case .ed25519:
                _ = try Curve25519.Signing.PrivateKey(sshEd25519: key, decryptionKey: decryptionKey)
                return Credential(
                    kind: .ed25519, user: user, keyPath: path, keyText: key, passphrase: passphrase
                )
            case .rsa:
                _ = try Insecure.RSA.PrivateKey(sshRsa: key, decryptionKey: decryptionKey)
                return Credential(
                    kind: .rsa, user: user, keyPath: path, keyText: key, passphrase: passphrase
                )
            case .ecdsaP256, .ecdsaP384, .ecdsaP521:
                throw ServiceError.unreadableKey(
                    "Citadel ne sait charger que l'Ed25519 et le RSA, pas "
                        + (description.type?.displayName ?? "ECDSA")
                )
            case nil:
                throw ServiceError.unreadableKey(description.unknownType ?? "type inconnu")
            }
        } catch let error as ServiceError {
            throw error
        } catch {
            throw .unreadableKey(
                description.isEncrypted ? "passphrase refusée" : String(describing: error)
            )
        }
    }

    private nonisolated func readable(_ error: any Error) -> String {
        if let status = error as? SFTPError { return String(describing: status) }
        if error is AuthenticationFailed { return Self.authenticationAdvice }
        if let client = error as? SSHClientError {
            switch client {
            case .allAuthenticationOptionsFailed: return Self.authenticationAdvice
            case .channelCreationFailed: return "le serveur a refusé d'ouvrir un canal"
            default: return "méthode d'authentification non prise en charge"
            }
        }
        return error.localizedDescription
    }

    /// « SSHClientError error 4 » n'apprend rien à personne : ce qui manque, c'est quoi corriger.
    private static let authenticationAdvice =
        "clé refusée par le serveur. Renseignez la bonne clé dans la fiche de l'hôte — le SFTP lit "
        + "les clés sur disque et ne sait pas se servir de l'agent SSH, contrairement au terminal"

}
