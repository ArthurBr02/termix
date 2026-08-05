import Foundation

/// Exporte et importe la configuration complète. Ne présente rien : il assemble, résume, applique.
@MainActor
@Observable
final class ConfigTransfer {
    @ObservationIgnored private let layouts: LayoutStore
    @ObservationIgnored private let hosts: HostStore
    @ObservationIgnored private let workspaces: WorkspaceStore
    @ObservationIgnored private let snippets: SnippetStore
    @ObservationIgnored private let preferences: PreferencesStore
    @ObservationIgnored private let cronHistory: CronHistoryStore

    private(set) var lastError: String?

    init(
        layouts: LayoutStore,
        hosts: HostStore,
        workspaces: WorkspaceStore,
        snippets: SnippetStore,
        preferences: PreferencesStore,
        cronHistory: CronHistoryStore
    ) {
        self.layouts = layouts
        self.hosts = hosts
        self.workspaces = workspaces
        self.snippets = snippets
        self.preferences = preferences
        self.cronHistory = cronHistory
    }

    static func defaultFilename(now: Date = Date()) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd"
        return "termix-export-\(formatter.string(from: now)).json"
    }

    /// Charge tout avant de photographier : `CronHistoryStore` n'est lu que par la fenêtre du
    /// planificateur, et un export lancé sans l'avoir ouverte partirait avec un historique vide.
    func current() async -> ConfigArchive.Documents {
        await layouts.load()
        await hosts.load()
        await workspaces.load()
        await snippets.load()
        await preferences.load()
        await cronHistory.load()
        return ConfigArchive.Documents(
            hosts: hosts.snapshot(),
            snippets: snippets.snapshot(),
            layouts: layouts.snapshot(),
            workspaces: workspaces.snapshot(),
            preferences: preferences.snapshot(),
            cronHistory: cronHistory.snapshot()
        )
    }

    func export() async -> ConfigArchive {
        ConfigArchive(exportedAt: Date(), documents: await current())
    }

    func write(to url: URL) async {
        do {
            try await export().encoded().write(to: url, options: .atomic)
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("export de configuration : \(String(describing: error))")
        }
    }

    func apply(_ archive: ConfigArchive, mode: ConfigArchive.ImportMode) async {
        let result = archive.applied(to: await current(), mode: mode)
        if let document = result.hosts { await hosts.adopt(document) }
        if let document = result.snippets { await snippets.adopt(document) }
        if let document = result.layouts { await layouts.adopt(document) }
        if let document = result.workspaces { await workspaces.adopt(document) }
        if let document = result.preferences { await preferences.adopt(document) }
        if let document = result.cronHistory { await cronHistory.adopt(document) }
    }

    /// Chemin du dossier de configuration, pour l'onglet « Données ».
    static var directory: URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? FileManager.default.homeDirectoryForCurrentUser.appending(path: "Library/Application Support")
        return base.appending(path: "Termix")
    }
}
