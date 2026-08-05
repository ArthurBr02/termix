import Foundation

/// Le sous-système SFTP d'un hôte, ouvert **par le canal de contrôle**.
///
/// `ssh -s <hôte> sftp` se greffe sur la connexion que le terminal a déjà établie : pas de seconde
/// authentification, donc l'agent, la 2FA, une clé FIDO, un `ProxyCommand` ou une chaîne de rebonds
/// fonctionnent ici exactement comme dans le terminal, et la clé d'hôte a déjà été vérifiée par
/// `ssh`. C'est ce qui remplace Citadel, qui ne savait rien faire de tout ça.
///
/// Les tuyaux passent par `DispatchIO` : les descripteurs sont des entiers, les données livrées
/// sont `Sendable`, et rien ne bloque l'acteur. L'ordre d'arrivée est garanti par le flux
/// intermédiaire — deux `Task` concurrentes ne le seraient pas, et un octet dans le désordre
/// désynchronise le protocole pour de bon.
actor SFTPTransport {
    enum TransportError: Error, Equatable, CustomStringConvertible {
        case unavailable
        case launchFailed(String)
        case closed
        case protocolError(String)
        case status(SFTPWire.StatusCode, String)

        var description: String {
            switch self {
            case .unavailable:
                "aucune session ouverte vers cet hôte : le SFTP passe par la connexion du terminal"
            case let .launchFailed(reason):
                "ssh n'a pas pu être lancé : \(reason)"
            case .closed:
                "la connexion SFTP s'est fermée"
            case let .protocolError(reason):
                "réponse SFTP inattendue : \(reason)"
            case let .status(code, message):
                message.isEmpty ? code.explanation : message
            }
        }
    }

    /// Taille des morceaux de lecture et d'écriture. 32 Kio est ce qu'`sftp` d'OpenSSH emploie
    /// lui-même, et ce qui tient sans discussion dans le paquet maximal de tous les serveurs.
    static let chunkSize = 32 * 1024

    private let endpoint: ControlEndpoint

    private var process: Process?
    private var input: DispatchIO?
    private var output: DispatchIO?
    private var reader: Task<Void, Never>?
    private var pending: [UInt32: CheckedContinuation<SFTPWire.Response, any Error>] = [:]
    private var nextID: UInt32 = 0
    private var buffer: [UInt8] = []
    private var isOpen = false

    init(endpoint: ControlEndpoint) {
        self.endpoint = endpoint
    }

    var isActive: Bool { isOpen }

    // MARK: - Ouverture

    func open() async throws(TransportError) {
        guard !isOpen else { return }

        let process = Process()
        process.executableURL = URL(filePath: SSHCommandBuilder.executable)
        process.arguments = endpoint.arguments(subsystem: "sftp")

        let toServer = Pipe()
        let fromServer = Pipe()
        process.standardInput = toServer
        process.standardOutput = fromServer
        process.standardError = FileHandle.nullDevice

        do {
            try process.run()
        } catch {
            throw .launchFailed(error.localizedDescription)
        }
        self.process = process

        let writeFD = toServer.fileHandleForWriting.fileDescriptor
        let readFD = fromServer.fileHandleForReading.fileDescriptor
        let queue = DispatchQueue(label: "com.arthurbratigny.Termix.sftp")

        input = DispatchIO(type: .stream, fileDescriptor: writeFD, queue: queue) { _ in
            close(writeFD)
        }
        input?.setLimit(lowWater: 1)

        let (stream, continuation) = AsyncStream<[UInt8]>.makeStream()
        let output = DispatchIO(type: .stream, fileDescriptor: readFD, queue: queue) { _ in
            close(readFD)
        }
        self.output = output
        output.setLimit(lowWater: 1)
        output.read(offset: 0, length: .max, queue: queue) { done, data, _ in
            if let data, !data.isEmpty { continuation.yield(Array(data)) }
            if done { continuation.finish() }
        }

        reader = Task { [weak self] in
            for await chunk in stream {
                await self?.ingest(chunk)
            }
            await self?.finish()
        }

        isOpen = true
        guard case let .version(version) = try await send(SFTPWire.initialize(), id: 0) else {
            await shutdown()
            throw .protocolError("le serveur n'a pas annoncé sa version")
        }
        guard version >= 3 else {
            await shutdown()
            throw .protocolError("version SFTP \(version), non prise en charge")
        }
    }

    func shutdown() async {
        isOpen = false
        reader?.cancel()
        reader = nil
        input?.close(flags: .stop)
        input = nil
        output?.close(flags: .stop)
        output = nil
        process?.terminate()
        process = nil
        failAll(with: TransportError.closed)
    }

    // MARK: - Requêtes

    /// Envoie une requête et attend sa réponse.
    ///
    /// - Parameter id: `0` pour l'initialisation, seule requête sans identifiant : sa réponse
    ///   `VERSION` n'en porte pas non plus.
    private func send(_ packet: [UInt8], id: UInt32) async throws(TransportError) -> SFTPWire.Response {
        guard isOpen, let input else { throw .unavailable }

        do {
            return try await withCheckedThrowingContinuation { continuation in
                pending[id] = continuation
                let data = packet.withUnsafeBufferPointer { DispatchData(bytes: $0) }
                input.write(offset: 0, data: data, queue: .global()) { [weak self] done, _, error in
                    guard done, error != 0 else { return }
                    Task { await self?.fail(id, with: TransportError.closed) }
                }
            }
        } catch {
            throw (error as? TransportError) ?? .closed
        }
    }

    /// Requête ordinaire : alloue un identifiant, et refuse une réponse d'erreur.
    private func request(_ make: (UInt32) -> [UInt8]) async throws(TransportError) -> SFTPWire.Response {
        nextID &+= 1
        // Zéro est réservé à l'initialisation.
        if nextID == 0 { nextID = 1 }
        let id = nextID
        let response = try await send(make(id), id: id)

        if case let .status(_, code, message) = response, !code.isSuccess, code != .endOfFile {
            throw .status(code, message)
        }
        return response
    }

    // MARK: - Opérations

    func realPath(_ path: String) async throws(TransportError) -> String {
        let response = try await request { SFTPWire.path(.realpath, id: $0, path: path) }
        guard case let .names(_, entries) = response, let first = entries.first else {
            throw .protocolError("chemin introuvable : \(path)")
        }
        return first.filename
    }

    func attributes(of path: String) async throws(TransportError) -> SFTPWire.Attributes {
        let response = try await request { SFTPWire.path(.stat, id: $0, path: path) }
        guard case let .attributes(_, attributes) = response else {
            throw .protocolError("attributs illisibles : \(path)")
        }
        return attributes
    }

    func listDirectory(_ path: String) async throws(TransportError) -> [SFTPWire.Name] {
        let opened = try await request { SFTPWire.path(.opendir, id: $0, path: path) }
        guard case let .handle(_, handle) = opened else {
            throw .protocolError("dossier illisible : \(path)")
        }
        defer { Task { try? await self.closeHandle(handle) } }

        // Le serveur rend le contenu par paquets, jusqu'à un EOF : un seul READDIR ne suffit pas.
        var entries: [SFTPWire.Name] = []
        while true {
            let response = try await request { SFTPWire.readdir(id: $0, handle: handle) }
            switch response {
            case let .names(_, batch):
                entries += batch
            case .status:
                return entries
            default:
                throw .protocolError("réponse inattendue au listage")
            }
        }
    }

    func makeDirectory(_ path: String) async throws(TransportError) {
        _ = try await request { SFTPWire.mkdir(id: $0, path: path) }
    }

    func remove(_ path: String, isDirectory: Bool) async throws(TransportError) {
        _ = try await request {
            SFTPWire.path(isDirectory ? .rmdir : .remove, id: $0, path: path)
        }
    }

    func rename(from: String, to: String) async throws(TransportError) {
        _ = try await request { SFTPWire.rename(id: $0, from: from, to: to) }
    }

    func setPermissions(_ mode: UInt32, at path: String) async throws(TransportError) {
        _ = try await request {
            SFTPWire.setstat(id: $0, path: path, attributes: .init(permissions: mode))
        }
    }

    // MARK: - Fichiers

    func openFile(
        _ path: String, flags: SFTPWire.OpenFlags, attributes: SFTPWire.Attributes = .none
    ) async throws(TransportError) -> [UInt8] {
        let response = try await request {
            SFTPWire.open(id: $0, path: path, flags: flags, attributes: attributes)
        }
        guard case let .handle(_, handle) = response else {
            throw .protocolError("fichier inaccessible : \(path)")
        }
        return handle
    }

    /// Lit un morceau. Rend `nil` à la fin du fichier.
    func readChunk(_ handle: [UInt8], at offset: UInt64) async throws(TransportError) -> Data? {
        let response = try await request {
            SFTPWire.read(id: $0, handle: handle, offset: offset, length: UInt32(Self.chunkSize))
        }
        switch response {
        case let .data(_, bytes):
            return Data(bytes)
        case let .status(_, code, _) where code == .endOfFile:
            return nil
        default:
            throw .protocolError("réponse inattendue à une lecture")
        }
    }

    func writeChunk(_ handle: [UInt8], at offset: UInt64, bytes: Data) async throws(TransportError) {
        _ = try await request {
            SFTPWire.write(id: $0, handle: handle, offset: offset, bytes: Array(bytes))
        }
    }

    func closeHandle(_ handle: [UInt8]) async throws(TransportError) {
        _ = try await request { SFTPWire.close(id: $0, handle: handle) }
    }

    // MARK: - Flux entrant

    private func ingest(_ chunk: [UInt8]) {
        buffer += chunk
        while true {
            let packet: [UInt8]?
            do {
                packet = try SFTPWire.packet(from: &buffer)
            } catch {
                // Le flux est désynchronisé : rien ne peut plus en être tiré de fiable.
                failAll(with: TransportError.protocolError(String(describing: error)))
                Task { await shutdown() }
                return
            }
            guard let packet else { return }

            do {
                let response = try SFTPWire.response(packet)
                deliver(response)
            } catch {
                failAll(with: TransportError.protocolError(String(describing: error)))
                Task { await shutdown() }
                return
            }
        }
    }

    private func deliver(_ response: SFTPWire.Response) {
        let id = response.id ?? 0
        guard let continuation = pending.removeValue(forKey: id) else { return }
        continuation.resume(returning: response)
    }

    private func finish() {
        isOpen = false
        failAll(with: TransportError.closed)
    }

    private func fail(_ id: UInt32, with error: any Error) {
        pending.removeValue(forKey: id)?.resume(throwing: error)
    }

    private func failAll(with error: any Error) {
        let waiting = pending
        pending.removeAll()
        for continuation in waiting.values { continuation.resume(throwing: error) }
    }
}
