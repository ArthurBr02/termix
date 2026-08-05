import AppKit
import Foundation

/// État d'un navigateur de fichiers : un volet local, un volet distant, une file de transferts.
@MainActor
@Observable
final class FileBrowserModel {
    let host: TermixHost
    let transfers = TransferQueue()

    private(set) var remotePath = "."
    private(set) var remoteEntries: [SFTPService.Entry] = []
    private(set) var isLoading = false
    private(set) var lastError: String?

    var localPath: String {
        didSet {
            localSelection.removeAll()
            reloadLocal()
        }
    }
    private(set) var localEntries: [LocalEntry] = []

    /// Ce qui est sélectionné de part et d'autre. Les identifiants sont les chemins, donc une
    /// sélection ne survit pas à un changement de dossier — ce qui est le comportement voulu.
    var localSelection: Set<String> = []
    var remoteSelection: Set<String> = []

    var selectedLocalEntries: [LocalEntry] {
        localEntries.filter { localSelection.contains($0.id) }
    }

    var selectedRemoteEntries: [SFTPService.Entry] {
        remoteEntries.filter { remoteSelection.contains($0.id) }
    }

    var showsHiddenFiles = false {
        didSet {
            reloadLocal()
            Task { await reloadRemote() }
        }
    }

    struct LocalEntry: Identifiable, Hashable {
        var name: String
        var path: String
        var size: UInt64
        var isDirectory: Bool
        var modified: Date?

        var id: String { path }
        var isHidden: Bool { name.hasPrefix(".") }
    }

    @ObservationIgnored
    private let service: SFTPService

    init(host: TermixHost, service: SFTPService) {
        self.host = host
        self.service = service
        localPath = FileManager.default.homeDirectoryForCurrentUser.path
        reloadLocal()
    }

    // MARK: - Volet distant

    func connect() async {
        guard remoteEntries.isEmpty else { return }
        do {
            remotePath = try await service.realPath(".")
        } catch {
            lastError = String(describing: error)
            return
        }
        await reloadRemote()
    }

    func reloadRemote() async {
        isLoading = true
        defer { isLoading = false }
        do {
            let entries = try await service.listDirectory(remotePath)
            remoteEntries = showsHiddenFiles ? entries : entries.filter { !$0.isHidden }
            lastError = nil
        } catch {
            lastError = String(describing: error)
        }
    }

    func openRemote(_ entry: SFTPService.Entry) async {
        guard entry.isDirectory || entry.isSymlink else { return }
        await navigateRemote(to: entry.path)
    }

    func navigateRemote(to path: String) async {
        let previous = remotePath
        remoteSelection.removeAll()
        remotePath = path
        await reloadRemote()
        // Un lien symbolique vers un fichier, ou un dossier sans droit de lecture : on revient
        // plutôt que de laisser le volet vide sans explication.
        if lastError != nil { remotePath = previous }
    }

    func remoteParent() async {
        let parent = (remotePath as NSString).deletingLastPathComponent
        await navigateRemote(to: parent.isEmpty ? "/" : parent)
    }

    func createRemoteDirectory(named name: String) async {
        do {
            try await service.createDirectory(remoteChild(name))
            await reloadRemote()
        } catch {
            lastError = String(describing: error)
        }
    }

    func rename(_ entry: SFTPService.Entry, to name: String) async {
        do {
            try await service.rename(from: entry.path, to: remoteChild(name))
            await reloadRemote()
        } catch {
            lastError = String(describing: error)
        }
    }

    func delete(_ entry: SFTPService.Entry) async {
        do {
            try await service.remove(entry)
            await reloadRemote()
        } catch {
            lastError = String(describing: error)
        }
    }

    func setPermissions(_ mode: UInt32, on entry: SFTPService.Entry) async {
        do {
            try await service.setPermissions(mode, at: entry.path)
            await reloadRemote()
        } catch {
            lastError = String(describing: error)
        }
    }

    func disconnect() async {
        transfers.cancelAll()
        for session in editSessions { session.stop() }
        editSessions.removeAll()
        await service.disconnect()
    }

    // MARK: - Volet local

    func reloadLocal() {
        let manager = FileManager.default
        let contents = (try? manager.contentsOfDirectory(atPath: localPath)) ?? []
        localEntries = contents.compactMap { name in
            let path = "\(localPath)/\(name)"
            var isDirectory: ObjCBool = false
            guard manager.fileExists(atPath: path, isDirectory: &isDirectory) else { return nil }
            let attributes = try? manager.attributesOfItem(atPath: path)
            return LocalEntry(
                name: name,
                path: path,
                size: (attributes?[.size] as? NSNumber)?.uint64Value ?? 0,
                isDirectory: isDirectory.boolValue,
                modified: attributes?[.modificationDate] as? Date
            )
        }
        .filter { showsHiddenFiles || !$0.isHidden }
        .sorted { left, right in
            left.isDirectory == right.isDirectory
                ? left.name.localizedStandardCompare(right.name) == .orderedAscending
                : left.isDirectory
        }
    }

    func localParent() {
        let parent = (localPath as NSString).deletingLastPathComponent
        localPath = parent.isEmpty ? "/" : parent
    }

    // MARK: - Édition distante

    private(set) var editSessions: [RemoteEditSession] = []

    func edit(_ entry: SFTPService.Entry) {
        guard !entry.isDirectory else { return }
        if let existing = editSessions.first(where: { $0.entry.path == entry.path }) {
            NSWorkspace.shared.open(existing.localURL)
            return
        }
        Task {
            do {
                let session = try await RemoteEditSession.open(
                    entry, service: service, hostID: host.id
                )
                editSessions.append(session)
            } catch {
                lastError = String(describing: error)
            }
        }
    }

    func closeEdit(_ session: RemoteEditSession) {
        session.stop()
        editSessions.removeAll { $0.id == session.id }
    }

    // MARK: - Transferts

    func upload(_ entry: LocalEntry) {
        let destination = remoteChild(entry.name)
        let service = service
        transfers.enqueue(
            direction: .upload, name: entry.name, destination: destination
        ) { report in
            if entry.isDirectory {
                try await service.uploadDirectory(from: entry.path, to: destination, progress: report)
            } else {
                try await service.upload(from: entry.path, to: destination, progress: report)
            }
        }
        watchForRefresh()
    }

    /// Dépôt venu du Finder : les chemins arrivent tout faits, sans passer par le volet local.
    func upload(paths: [String]) {
        let manager = FileManager.default
        for path in paths {
            var isDirectory: ObjCBool = false
            guard manager.fileExists(atPath: path, isDirectory: &isDirectory) else { continue }
            upload(LocalEntry(
                name: (path as NSString).lastPathComponent,
                path: path,
                size: 0,
                isDirectory: isDirectory.boolValue
            ))
        }
    }

    func download(_ entry: SFTPService.Entry) {
        let destination = "\(localPath)/\(entry.name)"
        let service = service
        let isDirectory = entry.isDirectory
        transfers.enqueue(
            direction: .download, name: entry.name, destination: destination
        ) { report in
            if isDirectory {
                try await service.downloadDirectory(
                    from: entry.path, to: destination, progress: report
                )
            } else {
                try await service.download(from: entry.path, to: destination, progress: report)
            }
        }
        watchForRefresh()
    }

    /// Copie ce qui est sélectionné vers l'autre volet, dans le dossier affiché.
    func uploadSelection() {
        for entry in selectedLocalEntries { upload(entry) }
    }

    func downloadSelection() {
        for entry in selectedRemoteEntries { download(entry) }
    }

    /// Rafraîchit les deux volets quand la file se vide, plutôt qu'à chaque fichier.
    private func watchForRefresh() {
        Task { [weak self] in
            while let self, transfers.hasActivity {
                try? await Task.sleep(for: .milliseconds(400))
            }
            guard let self else { return }
            reloadLocal()
            await reloadRemote()
        }
    }

    private func remoteChild(_ name: String) -> String {
        remotePath.hasSuffix("/") ? "\(remotePath)\(name)" : "\(remotePath)/\(name)"
    }
}
