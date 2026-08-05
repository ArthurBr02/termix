import Foundation

/// Contenu de `layouts.json`.
struct LayoutsDocument: StoredDocument {
    static let filename = "layouts.json"
    static let currentSchemaVersion = 1

    var schemaVersion: Int = Self.currentSchemaVersion
    var layouts: [GridLayout]
}

/// Les dispositions enregistrées, partagées par toutes les fenêtres.
@MainActor
@Observable
final class LayoutStore {
    private(set) var layouts: [GridLayout] = []
    /// Dernière erreur de lecture ou d'écriture, à présenter à l'utilisateur.
    private(set) var lastError: String?

    @ObservationIgnored
    private let store: JSONStore
    @ObservationIgnored
    private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage.
    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            layouts = try await store.load(LayoutsDocument.self)?.layouts ?? []
            lastError = nil
        } catch {
            // Un fichier illisible ne doit pas empêcher l'app de servir de terminal : on signale
            // et on continue avec une liste vide, sans jamais réécrire par-dessus.
            layouts = []
            lastError = String(describing: error)
            AppLogger.store.error("lecture de layouts.json : \(String(describing: error))")
        }
    }

    /// Enregistre une copie de la disposition courante sous un nom.
    func save(_ layout: GridLayout, named name: String) async {
        var copy = layout
        copy.id = UUID()
        copy.name = name.trimmingCharacters(in: .whitespacesAndNewlines)
        if copy.name.isEmpty { copy.name = "Disposition \(layouts.count + 1)" }

        layouts.append(copy)
        await persist()
    }

    func rename(_ layoutID: UUID, to name: String) async {
        guard let index = layouts.firstIndex(where: { $0.id == layoutID }) else { return }
        layouts[index].name = name
        await persist()
    }

    func delete(_ layoutID: UUID) async {
        layouts.removeAll { $0.id == layoutID }
        await persist()
    }

    func snapshot() -> LayoutsDocument { LayoutsDocument(layouts: layouts) }

    func adopt(_ document: LayoutsDocument) async {
        layouts = document.layouts
        await persist()
    }

    private func persist() async {
        do {
            try await store.save(LayoutsDocument(layouts: layouts))
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("écriture de layouts.json : \(String(describing: error))")
        }
    }
}
