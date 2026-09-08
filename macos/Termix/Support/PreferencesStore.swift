import Foundation

/// Contenu de `preferences.json`.
struct PreferencesDocument: StoredDocument {
    static let filename = "preferences.json"
    static let currentSchemaVersion = 1

    var schemaVersion: Int = Self.currentSchemaVersion
    var dangerRules: [DangerRule] = DangerRule.builtIn
    /// Sections repliées de la barre latérale. **Optionnel à dessein** : un champ obligatoire
    /// ajouté après coup rendrait illisibles les fichiers déjà écrits, faute de clé à décoder.
    var collapsedSidebarSections: [String]?
    /// Optionnel, comme au-dessus : absent des fichiers écrits avant que le réglage existe.
    var optionAsMeta: Bool?
}

/// Les réglages de l'application, partagés par toutes les fenêtres.
@MainActor
@Observable
final class PreferencesStore {
    private(set) var dangerRules: [DangerRule] = DangerRule.builtIn
    /// Sections repliées de la barre latérale, par leur identifiant.
    private(set) var collapsedSidebarSections: Set<String> = []
    /// Vrai quand ⌥ préfixe la frappe d'un ESC, comme la touche Meta des terminaux d'antan. Faux
    /// rend la touche à macOS, qui compose alors les caractères de la disposition clavier.
    private(set) var optionAsMeta = true
    private(set) var lastError: String?

    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage.
    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            let document = try await store.load(PreferencesDocument.self)
            dangerRules = Self.merged(document?.dangerRules ?? DangerRule.builtIn)
            collapsedSidebarSections = Set(document?.collapsedSidebarSections ?? [])
            optionAsMeta = document?.optionAsMeta ?? true
            lastError = nil
        } catch {
            dangerRules = DangerRule.builtIn
            lastError = String(describing: error)
            AppLogger.store.error("lecture de preferences.json : \(String(describing: error))")
        }
    }

    /// Complète le fichier avec les règles livrées qu'il ne connaît pas encore.
    ///
    /// Une version qui ajoute un motif doit protéger les installations existantes sans écraser ce
    /// que l'utilisateur a désactivé : la clé fait foi, pas l'ordre ni l'identifiant.
    private static func merged(_ stored: [DangerRule]) -> [DangerRule] {
        let knownKeys = Set(stored.compactMap(\.key))
        return stored + DangerRule.builtIn.filter { rule in
            guard let key = rule.key else { return false }
            return !knownKeys.contains(key)
        }
    }

    func save(_ rule: DangerRule) async {
        if let index = dangerRules.firstIndex(where: { $0.id == rule.id }) {
            dangerRules[index] = rule
        } else {
            dangerRules.append(rule)
        }
        await persist()
    }

    func setEnabled(_ isEnabled: Bool, for id: UUID) async {
        guard let index = dangerRules.firstIndex(where: { $0.id == id }) else { return }
        dangerRules[index].isEnabled = isEnabled
        await persist()
    }

    /// Ne supprime que les règles de l'utilisateur. Une règle livrée se désactive : une liste
    /// amputée par accident laisserait croire à une protection encore entière.
    func delete(_ id: UUID) async {
        guard let rule = dangerRules.first(where: { $0.id == id }), !rule.isBuiltIn else { return }
        dangerRules.removeAll { $0.id == id }
        await persist()
    }

    /// Rétablit les motifs livrés, en conservant ceux de l'utilisateur.
    func restoreBuiltInRules() async {
        dangerRules = DangerRule.builtIn + dangerRules.filter { !$0.isBuiltIn }
        await persist()
    }

    /// Replie ou déplie une section de la barre latérale.
    func setSidebarSection(_ identifier: String, collapsed: Bool) async {
        if collapsed {
            collapsedSidebarSections.insert(identifier)
        } else {
            collapsedSidebarSections.remove(identifier)
        }
        await persist()
    }

    func setOptionAsMeta(_ isEnabled: Bool) async {
        guard isEnabled != optionAsMeta else { return }
        optionAsMeta = isEnabled
        await persist()
    }

    func snapshot() -> PreferencesDocument {
        PreferencesDocument(
            dangerRules: dangerRules,
            collapsedSidebarSections: collapsedSidebarSections.sorted(),
            optionAsMeta: optionAsMeta
        )
    }

    func adopt(_ document: PreferencesDocument) async {
        dangerRules = Self.merged(document.dangerRules)
        collapsedSidebarSections = Set(document.collapsedSidebarSections ?? [])
        optionAsMeta = document.optionAsMeta ?? true
        await persist()
    }

    private func persist() async {
        do {
            try await store.save(snapshot())
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("écriture de preferences.json : \(String(describing: error))")
        }
    }
}
