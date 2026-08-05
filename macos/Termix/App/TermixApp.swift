import SwiftUI

@main
struct TermixApp: App {
    /// Dispositions, hôtes et workspaces sont partagés par toutes les fenêtres, contrairement à
    /// l'état de grille, qui est propre à chacune.
    @State private var layouts = LayoutStore()
    @State private var hosts = HostStore()
    @State private var workspaces = WorkspaceStore()
    @State private var snippets = SnippetStore()
    @State private var preferences = PreferencesStore()
    @State private var cronHistory = CronHistoryStore()
    @State private var transfer: ConfigTransfer

    init() {
        let layouts = LayoutStore()
        let hosts = HostStore()
        let workspaces = WorkspaceStore()
        let snippets = SnippetStore()
        let preferences = PreferencesStore()
        let cronHistory = CronHistoryStore()
        _layouts = State(initialValue: layouts)
        _hosts = State(initialValue: hosts)
        _workspaces = State(initialValue: workspaces)
        _snippets = State(initialValue: snippets)
        _preferences = State(initialValue: preferences)
        _cronHistory = State(initialValue: cronHistory)
        _transfer = State(initialValue: ConfigTransfer(
            layouts: layouts, hosts: hosts, workspaces: workspaces,
            snippets: snippets, preferences: preferences, cronHistory: cronHistory
        ))
    }

    var body: some Scene {
        // `WindowGroup(for:)` plutôt qu'un groupe simple : c'est ce qui permet d'ouvrir un
        // workspace précis dans un nouvel onglet, en passant son identifiant à `openWindow`.
        // Une valeur absente signifie « fenêtre neuve ».
        WindowGroup(for: UUID.self) { $workspaceID in
            RootView(
                workspaceID: workspaceID,
                layouts: layouts,
                hosts: hosts,
                workspaces: workspaces,
                snippets: snippets,
                preferences: preferences,
                transfer: transfer
            )
            // Chaque fenêtre de workspace partage le même identifiant d'onglet : c'est ce qui
            // autorise macOS à les regrouper en onglets natifs (voir WindowConfigurator).
            .background(WindowConfigurator(tabbingIdentifier: WindowTabbing.workspaceIdentifier))
        }
        .commands { TermixCommands() }

        // Fenêtre à part plutôt qu'une feuille : on garde le terminal visible pendant qu'on
        // transfère, et plusieurs hôtes peuvent s'explorer en parallèle.
        WindowGroup(id: FileBrowserWindow.identifier, for: UUID.self) { $hostID in
            if let hostID, let host = hosts[hostID], let service = hosts.sftpService(for: hostID) {
                FileBrowserView(host: host, service: service)
            } else {
                ContentUnavailableView("Hôte introuvable", systemImage: "server.rack")
            }
        }

        // Une fenêtre par hôte : trois panes vers la même machine partagent le même état
        // d'édition, et le terminal reste utilisable à côté.
        WindowGroup(id: SchedulerWindow.identifier, for: UUID.self) { $hostID in
            if let hostID, let host = hosts[hostID], let service = hosts.cronService(for: hostID) {
                SchedulerView(model: SchedulerModel(
                    host: host, service: service, history: cronHistory
                ))
                .task { await cronHistory.load() }
            } else {
                ContentUnavailableView("Hôte introuvable", systemImage: "clock.badge.questionmark")
            }
        }

        Settings {
            PreferencesView(preferences: preferences, hosts: hosts, transfer: transfer)
        }
    }
}
