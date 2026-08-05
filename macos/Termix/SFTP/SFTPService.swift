import Foundation

/// Accès SFTP à un hôte, par le sous-système ouvert sur la connexion du terminal.
///
/// Termix ne s'authentifie pas lui-même et ne lit aucune clé : `ssh` l'a déjà fait pour la session
/// que l'utilisateur a ouverte, et le SFTP se greffe dessus. Tout ce qui marche dans le terminal
/// marche ici — agent, clé matérielle, 2FA, `ProxyCommand`, rebonds — sans rien réimplémenter.
/// Contrepartie assumée : **sans session ouverte vers l'hôte, pas de SFTP**.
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
        case noSession(String)
        case connection(String)
        case operation(String)

        var description: String {
            switch self {
            case let .noSession(name):
                "aucune session ouverte vers « \(name) » : le transfert de fichiers passe par la "
                    + "connexion du terminal. Ouvrez d'abord cet hôte dans un pane."
            case let .connection(reason):
                "connexion SFTP impossible : \(reason)"
            case let .operation(reason):
                reason
            }
        }
    }

    let host: TermixHost
    private let endpoint: ControlEndpoint
    private var transport: SFTPTransport?

    init(host: TermixHost, controlPath: String) throws(SSHCommandBuilder.BuildError) {
        self.host = host
        endpoint = try SSHCommandBuilder.controlEndpoint(for: host, controlPath: controlPath)
    }

    // MARK: - Opérations

    func realPath(_ path: String) async throws(ServiceError) -> String {
        try await run { try await $0.realPath(path) }
    }

    func listDirectory(_ path: String) async throws(ServiceError) -> [Entry] {
        let directory = path.hasSuffix("/") ? String(path.dropLast()) : path
        let names = try await run { try await $0.listDirectory(path) }

        return names
            .filter { $0.filename != "." && $0.filename != ".." }
            .map { name in
                Entry(
                    name: name.filename,
                    path: "\(directory)/\(name.filename)",
                    size: name.attributes.size ?? 0,
                    permissions: name.attributes.permissions ?? 0,
                    modified: name.attributes.modified
                )
            }
            .sorted { left, right in
                left.isDirectory == right.isDirectory
                    ? left.name.localizedStandardCompare(right.name) == .orderedAscending
                    : left.isDirectory
            }
    }

    func attributes(at path: String) async throws(ServiceError) -> Entry {
        let attributes = try await run { try await $0.attributes(of: path) }
        return Entry(
            name: (path as NSString).lastPathComponent,
            path: path,
            size: attributes.size ?? 0,
            permissions: attributes.permissions ?? 0,
            modified: attributes.modified
        )
    }

    func read(_ path: String) async throws(ServiceError) -> Data {
        try await run { transport in
            let handle = try await transport.openFile(path, flags: .read)
            var data = Data()
            var offset: UInt64 = 0
            while let chunk = try await transport.readChunk(handle, at: offset) {
                data += chunk
                offset += UInt64(chunk.count)
            }
            try await transport.closeHandle(handle)
            return data
        }
    }

    func write(_ data: Data, to path: String) async throws(ServiceError) {
        try await run { transport in
            let handle = try await transport.openFile(path, flags: [.write, .create, .truncate])
            var offset = 0
            while offset < data.count {
                let end = min(offset + SFTPTransport.chunkSize, data.count)
                try await transport.writeChunk(
                    handle, at: UInt64(offset), bytes: data[offset..<end]
                )
                offset = end
            }
            try await transport.closeHandle(handle)
        }
    }

    func createDirectory(_ path: String) async throws(ServiceError) {
        try await run { try await $0.makeDirectory(path) }
    }

    func rename(from: String, to: String) async throws(ServiceError) {
        try await run { try await $0.rename(from: from, to: to) }
    }

    func remove(_ entry: Entry) async throws(ServiceError) {
        try await run { try await $0.remove(entry.path, isDirectory: entry.isDirectory) }
    }

    func setPermissions(_ mode: UInt32, at path: String) async throws(ServiceError) {
        try await run { try await $0.setPermissions(mode, at: path) }
    }

    func disconnect() async {
        await transport?.shutdown()
        transport = nil
    }

    // MARK: - Transferts

    func upload(
        from localPath: String,
        to remotePath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        guard let file = FileHandle(forReadingAtPath: localPath) else {
            throw .operation("« \(localPath) » est illisible")
        }
        defer { try? file.close() }
        let attributes = try? FileManager.default.attributesOfItem(atPath: localPath)
        let total = (attributes?[.size] as? NSNumber)?.uint64Value ?? 0

        try await run { transport in
            let handle = try await transport.openFile(
                remotePath, flags: [.write, .create, .truncate]
            )
            var offset: UInt64 = 0
            while let chunk = try file.read(upToCount: SFTPTransport.chunkSize), !chunk.isEmpty {
                try Task.checkCancellation()
                try await transport.writeChunk(handle, at: offset, bytes: chunk)
                offset += UInt64(chunk.count)
                progress(Double(offset) / Double(max(total, 1)))
            }
            try await transport.closeHandle(handle)
        }
        progress(1)
    }

    func download(
        from remotePath: String,
        to localPath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        let total = try await attributes(at: remotePath).size

        guard FileManager.default.createFile(atPath: localPath, contents: nil),
              let file = FileHandle(forWritingAtPath: localPath)
        else { throw .operation("« \(localPath) » n'a pas pu être créé") }
        defer { try? file.close() }

        do {
            try await run { transport in
                let handle = try await transport.openFile(remotePath, flags: .read)
                var offset: UInt64 = 0
                while let chunk = try await transport.readChunk(handle, at: offset) {
                    try Task.checkCancellation()
                    try file.write(contentsOf: chunk)
                    offset += UInt64(chunk.count)
                    progress(Double(offset) / Double(max(total, 1)))
                }
                try await transport.closeHandle(handle)
            }
        } catch {
            // Un fichier local à moitié reçu n'appartient à personne : on l'efface.
            try? FileManager.default.removeItem(atPath: localPath)
            throw error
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
        let relatives = Self.walk(localPath)
        try? await createDirectory(remotePath)

        for (index, relative) in relatives.enumerated() {
            if Task.isCancelled { throw .operation("envoi annulé") }
            let source = "\(localPath)/\(relative)"
            let target = "\(remotePath)/\(relative)"
            var isDirectory: ObjCBool = false
            guard manager.fileExists(atPath: source, isDirectory: &isDirectory) else { continue }

            if isDirectory.boolValue {
                try? await createDirectory(target)
            } else {
                let done = Double(index) / Double(max(relatives.count, 1))
                let step = 1 / Double(max(relatives.count, 1))
                try await upload(from: source, to: target) { fraction in
                    progress(done + fraction * step)
                }
            }
        }
        progress(1)
    }

    /// Reçoit un dossier avec son contenu.
    ///
    /// L'arborescence distante est parcourue en largeur plutôt qu'en profondeur récursive : on
    /// connaît ainsi le nombre de fichiers avant de commencer, donc la progression veut dire
    /// quelque chose. Un dossier illisible est sauté, pas fatal — c'est fréquent sous un compte
    /// non privilégié, et abandonner tout le transfert pour ça serait absurde.
    func downloadDirectory(
        from remotePath: String,
        to localPath: String,
        progress: @Sendable @escaping (Double) -> Void
    ) async throws(ServiceError) {
        var directories = [(remote: remotePath, local: localPath)]
        var files: [(remote: String, local: String)] = []

        while let current = directories.popLast() {
            if Task.isCancelled { throw .operation("réception annulée") }
            try? FileManager.default.createDirectory(
                atPath: current.local, withIntermediateDirectories: true
            )
            guard let entries = try? await listDirectory(current.remote) else { continue }
            for entry in entries {
                let target = "\(current.local)/\(entry.name)"
                if entry.isDirectory {
                    directories.append((entry.path, target))
                } else if !entry.isSymlink {
                    files.append((entry.path, target))
                }
            }
        }

        for (index, file) in files.enumerated() {
            if Task.isCancelled { throw .operation("réception annulée") }
            let done = Double(index) / Double(max(files.count, 1))
            let step = 1 / Double(max(files.count, 1))
            try await download(from: file.remote, to: file.local) { fraction in
                progress(done + fraction * step)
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

    // MARK: - Connexion

    /// Joue une opération sur le sous-système, en l'ouvrant au besoin.
    private func run<T>(_ body: (SFTPTransport) async throws -> T) async throws(ServiceError) -> T {
        let transport = try await connected()
        do {
            return try await body(transport)
        } catch let error as SFTPTransport.TransportError {
            if error == .unavailable || error == .closed {
                // La session est tombée depuis : on oublie ce transport, le suivant réessaiera.
                await disconnect()
                throw .noSession(host.name)
            }
            throw .operation(String(describing: error))
        } catch is CancellationError {
            throw .operation("opération annulée")
        } catch {
            throw .operation(String(describing: error))
        }
    }

    private func connected() async throws(ServiceError) -> SFTPTransport {
        if let transport, await transport.isActive { return transport }

        let opened = SFTPTransport(endpoint: endpoint)
        do {
            try await opened.open()
        } catch {
            switch error {
            case .unavailable, .closed: throw .noSession(host.name)
            default: throw .connection(String(describing: error))
            }
        }
        transport = opened
        return opened
    }
}
