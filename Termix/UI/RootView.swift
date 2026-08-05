import SwiftUI

/// Contenu d'une fenêtre — ou d'un onglet : la barre latérale et la grille de terminaux.
struct RootView: View {
    /// Workspace à ouvrir. `nil` pour une fenêtre neuve.
    let workspaceID: UUID?
    let layouts: LayoutStore
    let hosts: HostStore
    let workspaces: WorkspaceStore

    @Environment(\.openWindow) private var openWindow

    @State private var state = AppState()
    @State private var columnVisibility = NavigationSplitViewVisibility.all
    @State private var isNamingLayout = false
    @State private var layoutName = ""
    @State private var isNamingWorkspace = false
    @State private var workspaceName = ""

    var body: some View {
        NavigationSplitView(columnVisibility: $columnVisibility) {
            SidebarView(
                state: state,
                layouts: layouts,
                hosts: hosts,
                workspaces: workspaces,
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
            isNamingLayout = true
        })
        .focusedSceneValue(\.workspaceSaveRequest, WorkspaceSaveRequest {
            workspaceName = state.workspace?.name ?? "Workspace \(workspaces.workspaces.count + 1)"
            isNamingWorkspace = true
        })
        .sheet(isPresented: $isNamingLayout) {
            NameSheet(title: "Enregistrer la disposition", name: $layoutName) { name in
                Task { await layouts.save(state.layout, named: name) }
            }
        }
        .sheet(
            isPresented: .init(
                get: { state.shellIntegrationRequest != nil },
                set: { if !$0 { state.dismissShellIntegration() } }
            )
        ) {
            ShellIntegrationSheet(
                hostName: state.shellIntegrationRequest ?? "",
                insertInPane: { state.insertInFocusedPane($0) }
            )
        }
        .sheet(item: Binding(
            get: { state.passphrases.pending },
            set: { if $0 == nil { state.passphrases.cancel() } }
        )) { request in
            PassphraseSheet(request: request, vault: state.passphrases)
        }
        // Sans OSC 7, on ne devine pas le répertoire distant : l'utilisateur le nomme.
        .sheet(item: Binding(
            get: { state.pendingDrop },
            set: { if $0 == nil { state.pendingDrop = nil } }
        )) { drop in
            DropDestinationSheet(drop: drop) { state.confirmPendingDrop($0) }
        }
        .sheet(isPresented: $isNamingWorkspace) {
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
        }
        .task(id: workspaceID) {
            state.hosts = hosts
            guard state.workspace == nil, state.sessions.sessions.isEmpty else { return }

            // Tous les magasins avant toute décision. Restaurer un workspace sans avoir lu les
            // hôtes déclarerait orphelin chacun de ses panes distants : ils référencent des
            // serveurs qui existent, mais que le magasin n'a pas encore chargés.
            await layouts.load()
            await hosts.load()
            await workspaces.load()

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
        .onDisappear { state.shutdown() }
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

struct FocusedLayoutSaveKey: FocusedValueKey {
    typealias Value = LayoutSaveRequest
}

struct FocusedWorkspaceSaveKey: FocusedValueKey {
    typealias Value = WorkspaceSaveRequest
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
}
