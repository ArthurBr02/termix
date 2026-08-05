import Foundation

/// Les workspaces enregistrés, partagés par toutes les fenêtres.
@MainActor
@Observable
final class WorkspaceStore {
    private(set) var workspaces: [Workspace] = []
    private(set) var lastError: String?

    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    subscript(id: UUID) -> Workspace? {
        workspaces.first { $0.id == id }
    }

    /// Le dernier workspace ouvert, proposé au lancement.
    var mostRecent: Workspace? {
        workspaces
            .filter { $0.lastOpened != nil }
            .max { ($0.lastOpened ?? .distantPast) < ($1.lastOpened ?? .distantPast) }
    }

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage.
    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            workspaces = try await store.load(WorkspacesDocument.self)?.workspaces ?? []
            lastError = nil
        } catch {
            workspaces = []
            lastError = String(describing: error)
            AppLogger.store.error("lecture de workspaces.json : \(String(describing: error))")
        }
    }

    func save(_ workspace: Workspace) async {
        if let index = workspaces.firstIndex(where: { $0.id == workspace.id }) {
            workspaces[index] = workspace
        } else {
            workspaces.append(workspace)
        }
        sort()
        await persist()
    }

    func rename(_ id: UUID, to name: String) async {
        guard let index = workspaces.firstIndex(where: { $0.id == id }) else { return }
        workspaces[index].name = name
        sort()
        await persist()
    }

    func delete(_ id: UUID) async {
        workspaces.removeAll { $0.id == id }
        await persist()
    }

    /// Note l'ouverture, pour pouvoir reproposer le dernier workspace au lancement suivant.
    func markOpened(_ id: UUID) async {
        guard let index = workspaces.firstIndex(where: { $0.id == id }) else { return }
        workspaces[index].lastOpened = Date()
        await persist()
    }

    func snapshot() -> WorkspacesDocument { WorkspacesDocument(workspaces: workspaces) }

    func adopt(_ document: WorkspacesDocument) async {
        workspaces = document.workspaces
        sort()
        await persist()
    }

    private func sort() {
        workspaces.sort { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    private func persist() async {
        do {
            try await store.save(WorkspacesDocument(workspaces: workspaces))
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("écriture de workspaces.json : \(String(describing: error))")
        }
    }
}
