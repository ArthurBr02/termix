import Foundation

/// Les snippets enregistrés, partagés par toutes les fenêtres.
@MainActor
@Observable
final class SnippetStore {
    private(set) var snippets: [Snippet] = []
    private(set) var lastError: String?

    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    subscript(id: UUID) -> Snippet? {
        snippets.first { $0.id == id }
    }

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage.
    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            snippets = try await store.load(SnippetsDocument.self)?.snippets ?? []
            lastError = nil
        } catch {
            snippets = []
            lastError = String(describing: error)
            AppLogger.store.error("lecture de snippets.json : \(String(describing: error))")
        }
    }

    func save(_ snippet: Snippet) async {
        if let index = snippets.firstIndex(where: { $0.id == snippet.id }) {
            snippets[index] = snippet
        } else {
            snippets.append(snippet)
        }
        sort()
        await persist()
    }

    func delete(_ id: UUID) async {
        snippets.removeAll { $0.id == id }
        await persist()
    }

    func snapshot() -> SnippetsDocument { SnippetsDocument(snippets: snippets) }

    func adopt(_ document: SnippetsDocument) async {
        snippets = document.snippets
        sort()
        await persist()
    }

    private func sort() {
        snippets.sort { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    private func persist() async {
        do {
            try await store.save(SnippetsDocument(snippets: snippets))
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("écriture de snippets.json : \(String(describing: error))")
        }
    }
}
