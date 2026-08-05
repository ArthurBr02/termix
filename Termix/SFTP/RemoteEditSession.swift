import AppKit
import Foundation

/// Édition d'un fichier distant dans l'éditeur du Mac : copie locale, surveillance, ré-envoi.
///
/// La surveillance passe par deux sources vnode plutôt que par un simple `stat` répété. Un éditeur
/// qui enregistre « proprement » (BBEdit, VS Code, vim avec backupcopy=no) n'écrit pas dans le
/// fichier : il écrit à côté et renomme par-dessus. Le descripteur qu'on surveillait pointe alors un
/// inœud effacé, d'où le réarmement sur `.delete` et `.rename`.
@MainActor
@Observable
final class RemoteEditSession: Identifiable {
    enum State: Equatable, Sendable {
        case editing
        case uploading
        /// Le fichier a changé côté serveur depuis qu'on l'a pris : à l'utilisateur de trancher.
        case conflict
        case saved(Date)
        case failed(String)
    }

    let id = UUID()
    let entry: SFTPService.Entry
    let localURL: URL
    private(set) var state: State = .editing

    /// Ce que le serveur annonçait au téléchargement. Toute différence avant écriture est un
    /// conflit : quelqu'un d'autre a écrit entre-temps.
    private var remoteSize: UInt64
    private var remoteModified: Date?

    @ObservationIgnored private let service: SFTPService
    @ObservationIgnored private var fileSource: DispatchSourceFileSystemObject?
    @ObservationIgnored private var localSignature: (size: UInt64, modified: Date?)?

    init(entry: SFTPService.Entry, localURL: URL, service: SFTPService) {
        self.entry = entry
        self.localURL = localURL
        self.service = service
        remoteSize = entry.size
        remoteModified = entry.modified
        localSignature = Self.signature(of: localURL)
        watch()
    }

    /// Prépare la copie locale et ouvre l'éditeur par défaut.
    static func open(
        _ entry: SFTPService.Entry,
        service: SFTPService,
        hostID: UUID
    ) async throws -> RemoteEditSession {
        let directory = cacheDirectory(hostID: hostID, remotePath: entry.path)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let localURL = directory.appending(path: entry.name)

        let data = try await service.read(entry.path)
        try data.write(to: localURL, options: .atomic)

        let session = RemoteEditSession(entry: entry, localURL: localURL, service: service)
        NSWorkspace.shared.open(localURL)
        return session
    }

    /// Un dossier par fichier distant : deux `config.yml` de deux serveurs ne doivent pas se
    /// recouvrir, et le nom d'origine doit rester intact pour que l'éditeur colore la syntaxe.
    private static func cacheDirectory(hostID: UUID, remotePath: String) -> URL {
        let digest = String(format: "%016llx", UInt64(bitPattern: Int64(remotePath.hashValue)))
        return URL.cachesDirectory
            .appending(path: "Termix/remote-edit/\(hostID.uuidString)/\(digest)")
    }

    // MARK: - Surveillance

    private func watch() {
        fileSource?.cancel()
        let descriptor = Darwin.open(localURL.path, O_EVTONLY)
        guard descriptor >= 0 else { return }

        let source = DispatchSource.makeFileSystemObjectSource(
            fileDescriptor: descriptor,
            eventMask: [.write, .extend, .attrib, .delete, .rename],
            queue: .main
        )
        source.setEventHandler { [weak self] in
            MainActor.assumeIsolated {
                guard let self else { return }
                let events = source.data
                if events.contains(.delete) || events.contains(.rename) {
                    // Enregistrement atomique : le fichier a été remplacé, on se raccroche au
                    // nouveau. Un court délai laisse l'éditeur finir son renommage.
                    Task { @MainActor in
                        try? await Task.sleep(for: .milliseconds(150))
                        self.watch()
                        self.localFileChanged()
                    }
                } else {
                    self.localFileChanged()
                }
            }
        }
        source.setCancelHandler { Darwin.close(descriptor) }
        source.resume()
        fileSource = source
    }

    private func localFileChanged() {
        guard state != .uploading else { return }
        let current = Self.signature(of: localURL)
        // Une sauvegarde sans changement — et il y en a, un éditeur peut toucher les dates seules —
        // ne mérite pas un aller-retour réseau.
        guard current?.size != localSignature?.size
                || current?.modified != localSignature?.modified else { return }
        localSignature = current
        Task { await save() }
    }

    private static func signature(of url: URL) -> (size: UInt64, modified: Date?)? {
        guard let attributes = try? FileManager.default.attributesOfItem(atPath: url.path) else {
            return nil
        }
        return (
            (attributes[.size] as? NSNumber)?.uint64Value ?? 0,
            attributes[.modificationDate] as? Date
        )
    }

    // MARK: - Envoi

    /// Renvoie le fichier, sauf si le serveur a bougé depuis qu'on l'a pris.
    func save() async {
        state = .uploading
        do {
            let remote = try await service.attributes(at: entry.path)
            guard remote.size == remoteSize, remote.modified == remoteModified else {
                state = .conflict
                return
            }
            try await push()
        } catch {
            state = .failed(String(describing: error))
        }
    }

    /// Écrase la version du serveur, conflit ou pas.
    func overwrite() async {
        state = .uploading
        do {
            try await push()
        } catch {
            state = .failed(String(describing: error))
        }
    }

    /// Abandonne la copie locale et reprend celle du serveur.
    func reload() async {
        do {
            let data = try await service.read(entry.path)
            try data.write(to: localURL, options: .atomic)
            let remote = try await service.attributes(at: entry.path)
            remoteSize = remote.size
            remoteModified = remote.modified
            localSignature = Self.signature(of: localURL)
            state = .editing
            watch()
        } catch {
            state = .failed(String(describing: error))
        }
    }

    /// Dépose la version locale à côté de celle du serveur, sans rien écraser.
    func saveAsCopy() async {
        let copy = "\(entry.path).termix-\(Int(Date().timeIntervalSince1970))"
        do {
            let data = try Data(contentsOf: localURL)
            try await service.write(data, to: copy)
            state = .saved(Date())
        } catch {
            state = .failed(String(describing: error))
        }
    }

    private func push() async throws {
        let data = try Data(contentsOf: localURL)
        try await service.write(data, to: entry.path)
        let remote = try await service.attributes(at: entry.path)
        remoteSize = remote.size
        remoteModified = remote.modified
        state = .saved(Date())
    }

    func stop() {
        fileSource?.cancel()
        fileSource = nil
    }
}
