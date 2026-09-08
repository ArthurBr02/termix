import SwiftUI

/// Contenu d'une fenêtre — ou d'un onglet : la barre latérale et la grille de terminaux.
struct RootView: View {
    /// Workspace à ouvrir. `nil` pour une fenêtre neuve.
    let workspaceID: UUID?
    let layouts: LayoutStore
    let hosts: HostStore
    let workspaces: WorkspaceStore
    let snippets: SnippetStore
    let preferences: PreferencesStore
    let transfer: ConfigTransfer

    @Environment(\.openWindow) private var openWindow

    @State private var state = AppState()
    @State private var columnVisibility = NavigationSplitViewVisibility.all
    @State private var naming: NamingRequest?
    @State private var layoutName = ""
    @State private var workspaceName = ""
    @State private var pendingImport: PendingImport?

    /// Feuilles de la fenêtre, réunies sous un seul modificateur.
    ///
    /// Empiler plusieurs `.sheet` sur la même vue ne marche pas : SwiftUI n'en honore qu'une, et
    /// les feuilles ajoutées ensuite masquent silencieusement les précédentes — c'est ainsi que
    /// l'enregistrement de disposition avait cessé de répondre quand J3 a posé les siennes.
    private enum ActiveSheet: Identifiable {
        case danger(AppState.PendingCommand)
        case broadcast(AppState.PendingBroadcast)
        case snippet(Snippet)
        case palette
        case naming(NamingRequest)
        case shellIntegration(String)
        case drop(AppState.PendingDrop)
        case configImport(PendingImport)

        var id: String {
            switch self {
            case let .danger(pending): "danger-\(pending.id)"
            case let .broadcast(pending): "broadcast-\(pending.id)"
            case let .snippet(snippet): "snippet-\(snippet.id)"
            case .palette: "palette"
            case let .naming(request): "naming-\(request.rawValue)"
            case .shellIntegration: "shell-integration"
            case let .drop(drop): "drop-\(drop.id)"
            case let .configImport(pending): "import-\(pending.id)"
            }
        }
    }

    enum NamingRequest: String, Identifiable {
        case layout
        case workspace

        var id: String { rawValue }
    }

    private var activeSheet: ActiveSheet? {
        // Une frappe retenue passe avant tout le reste : elle bloque le clavier de l'utilisateur.
        if let pending = state.pendingCommand { return .danger(pending) }
        if let pending = state.pendingBroadcast { return .broadcast(pending) }
        if let snippet = state.pendingSnippet { return .snippet(snippet) }
        if state.isShowingPalette { return .palette }
        if let drop = state.pendingDrop { return .drop(drop) }
        if let name = state.shellIntegrationRequest { return .shellIntegration(name) }
        if let naming { return .naming(naming) }
        if let pendingImport { return .configImport(pendingImport) }
        return nil
    }

    private func dismissActiveSheet() {
        if state.pendingCommand != nil {
            state.cancelPendingCommand()
        } else if state.pendingBroadcast != nil {
            state.cancelPendingBroadcast()
        } else if state.pendingSnippet != nil {
            state.dismissSnippet()
        } else if state.isShowingPalette {
            state.isShowingPalette = false
        } else if state.pendingDrop != nil {
            state.pendingDrop = nil
        } else if state.shellIntegrationRequest != nil {
            state.dismissShellIntegration()
        } else if naming != nil {
            naming = nil
        } else {
            pendingImport = nil
        }
    }

    var body: some View {
        NavigationSplitView(columnVisibility: $columnVisibility) {
            SidebarView(
                state: state,
                layouts: layouts,
                hosts: hosts,
                workspaces: workspaces,
                snippets: snippets,
                preferences: preferences,
                openInNewTab: { openWindow(value: $0.id) }
            )
            .navigationSplitViewColumnWidth(min: 200, ideal: 230, max: 340)
        } detail: {
            GridView(state: state, hosts: hosts)
                .background(Color(nsColor: .underPageBackgroundColor))
        }
        .frame(minWidth: 760, minHeight: 440)
        // Le titre de fenêtre est aussi l'étiquette de l'onglet natif : nommer le workspace suffit
        // à nommer l'onglet, sans passer par AppKit.
        .navigationTitle(state.workspaceName)
        .focusedSceneValue(\.appState, state)
        .focusedSceneValue(\.layoutSaveRequest, LayoutSaveRequest {
            layoutName = "Disposition \(layouts.layouts.count + 1)"
            naming = .layout
        })
        .focusedSceneValue(\.workspaceSaveRequest, WorkspaceSaveRequest {
            workspaceName = state.workspace?.name ?? "Workspace \(workspaces.workspaces.count + 1)"
            naming = .workspace
        })
        .sheet(item: Binding(
            get: { activeSheet },
            set: { if $0 == nil { dismissActiveSheet() } }
        )) { sheet in
            switch sheet {
            case let .danger(pending):
                DangerConfirmationSheet(
                    pending: pending,
                    confirm: { state.confirmPendingCommand() },
                    cancel: { state.cancelPendingCommand() }
                )
            case let .broadcast(pending):
                BroadcastConfirmationSheet(
                    pending: pending,
                    confirm: { state.confirmPendingBroadcast() },
                    cancel: { state.cancelPendingBroadcast() }
                )
            case let .snippet(snippet):
                SnippetRunSheet(
                    snippet: snippet,
                    state: state,
                    run: { snippet, values, destination in
                        state.run(snippet, values: values, to: destination)
                    },
                    cancel: { state.dismissSnippet() }
                )
            case .palette:
                CommandPalette(
                    hosts: hosts,
                    workspaces: workspaces,
                    layouts: layouts,
                    snippets: snippets,
                    perform: activate
                )
            case .naming(.layout):
                NameSheet(title: "Enregistrer la disposition", name: $layoutName) { name in
                    Task { await layouts.save(state.layout, named: name) }
                }
            case .naming(.workspace):
                NameSheet(title: "Enregistrer le workspace", name: $workspaceName) { name in
                    Task {
                        // Réenregistrer sous le même nom remplace le workspace ouvert au lieu d'en
                        // créer un jumeau — c'est ce qu'on attend d'un Cmd+Maj+S répété.
                        let reused = state.workspace?.name == name ? state.workspace : nil
                        let captured = state.captureWorkspace(named: name, reusing: reused)
                        await workspaces.save(captured)
                        state.adopt(captured)
                    }
                }
            case let .shellIntegration(hostName):
                ShellIntegrationSheet(
                    hostName: hostName,
                    insertInPane: { state.insertInFocusedPane($0) }
                )
            // Sans OSC 7, on ne devine pas le répertoire distant : l'utilisateur le nomme.
            case let .drop(drop):
                DropDestinationSheet(drop: drop) { state.confirmPendingDrop($0) }
            case let .configImport(pending):
                ConfigImportSheet(
                    archive: pending.archive,
                    current: pending.current,
                    transfer: transfer,
                    liveHostIDs: state.liveHostIDs
                )
            }
        }
        .focusedSceneValue(\.configImportRequest, ConfigImportRequest {
            guard let archive = ConfigPanels.pickArchive() else { return }
            Task { pendingImport = PendingImport(archive: archive, current: await transfer.current()) }
        })
        .focusedSceneValue(\.configExportRequest, ConfigExportRequest {
            ConfigPanels.exportPanel(transfer)
        })
        .task(id: workspaceID) {
            state.hosts = hosts
            guard state.workspace == nil, state.sessions.sessions.isEmpty else { return }

            // Tous les magasins avant toute décision. Restaurer un workspace sans avoir lu les
            // hôtes déclarerait orphelin chacun de ses panes distants : ils référencent des
            // serveurs qui existent, mais que le magasin n'a pas encore chargés.
            await layouts.load()
            await hosts.load()
            await workspaces.load()
            await snippets.load()
            await preferences.load()
            state.dangerRules = preferences.dangerRules
            state.sessions.optionAsMeta = preferences.optionAsMeta

            if let workspaceID, let workspace = workspaces[workspaceID] {
                open(workspace)
            } else if workspaceID == nil, let recent = workspaces.mostRecent {
                // Fenêtre initiale de l'application : on reprend là où l'utilisateur s'était
                // arrêté. Un Cmd+N passe un identifiant neuf, donc s'ouvre vide — c'est voulu.
                open(recent)
            } else {
                state.bootstrap()
            }
            focusInitialPane()
        }
        // Un motif modifié dans les réglages vaut pour les fenêtres déjà ouvertes : sinon la
        // protection dépendrait de l'ordre dans lequel on a ouvert ses onglets.
        .onChange(of: preferences.dangerRules) { state.dangerRules = preferences.dangerRules }
        .onChange(of: preferences.optionAsMeta) { state.sessions.optionAsMeta = preferences.optionAsMeta }
        .onDisappear { state.shutdown() }
    }

    /// Ce que fait la palette une fois l'entrée choisie.
    private func activate(_ entry: CommandPalette.Entry) {
        state.isShowingPalette = false
        switch entry.kind {
        case let .host(id):
            state.openHost(id)
        case let .workspace(id):
            if let workspace = workspaces[id] { open(workspace) }
        case let .layout(id):
            if let layout = layouts.layouts.first(where: { $0.id == id }) { state.apply(layout) }
        case let .snippet(id):
            if let snippet = snippets[id] { state.requestSnippet(snippet) }
        }
    }

    private func open(_ workspace: Workspace) {
        state.open(workspace)
        Task { await workspaces.markOpened(workspace.id) }
    }

    private func focusInitialPane() {
        // Le terminal ne peut devenir premier répondant qu'une fois la fenêtre en place.
        DispatchQueue.main.async {
            if let cell = state.focusedCell { state.sessions[cell]?.focus() }
        }
    }
}

/// Action « enregistrer la disposition », exposée aux menus.
///
/// La feuille de saisie appartient à la fenêtre ; le menu ne peut que la déclencher.
struct LayoutSaveRequest: Equatable {
    let perform: () -> Void

    /// Toujours égales entre elles, et c'est indispensable : `body` reconstruit la requête à
    /// chaque passe, donc toute identité distincte ferait voir un changement à
    /// `focusedSceneValue`, qui redéclencherait `body` — boucle infinie de mise à jour. Ce qui
    /// compte est la fermeture, et elle vise toujours la fenêtre focalisée.
    static func == (lhs: LayoutSaveRequest, rhs: LayoutSaveRequest) -> Bool { true }
}

/// Même mécanisme pour « enregistrer le workspace ».
struct WorkspaceSaveRequest: Equatable {
    let perform: () -> Void

    static func == (lhs: WorkspaceSaveRequest, rhs: WorkspaceSaveRequest) -> Bool { true }
}

struct ConfigImportRequest: Equatable {
    let perform: () -> Void

    static func == (lhs: ConfigImportRequest, rhs: ConfigImportRequest) -> Bool { true }
}

struct ConfigExportRequest: Equatable {
    let perform: () -> Void

    static func == (lhs: ConfigExportRequest, rhs: ConfigExportRequest) -> Bool { true }
}

/// Archive choisie mais pas encore appliquée, avec l'état courant figé au moment du choix.
struct PendingImport: Identifiable {
    let id = UUID()
    let archive: ConfigArchive
    let current: ConfigArchive.Documents
}

struct FocusedLayoutSaveKey: FocusedValueKey {
    typealias Value = LayoutSaveRequest
}

struct FocusedWorkspaceSaveKey: FocusedValueKey {
    typealias Value = WorkspaceSaveRequest
}

struct FocusedConfigImportKey: FocusedValueKey {
    typealias Value = ConfigImportRequest
}

struct FocusedConfigExportKey: FocusedValueKey {
    typealias Value = ConfigExportRequest
}

extension FocusedValues {
    var layoutSaveRequest: LayoutSaveRequest? {
        get { self[FocusedLayoutSaveKey.self] }
        set { self[FocusedLayoutSaveKey.self] = newValue }
    }

    var workspaceSaveRequest: WorkspaceSaveRequest? {
        get { self[FocusedWorkspaceSaveKey.self] }
        set { self[FocusedWorkspaceSaveKey.self] = newValue }
    }

    var configImportRequest: ConfigImportRequest? {
        get { self[FocusedConfigImportKey.self] }
        set { self[FocusedConfigImportKey.self] = newValue }
    }

    var configExportRequest: ConfigExportRequest? {
        get { self[FocusedConfigExportKey.self] }
        set { self[FocusedConfigExportKey.self] = newValue }
    }
}
