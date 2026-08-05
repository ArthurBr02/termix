import SwiftUI

/// Contenu d'une fenêtre de workspace : la barre latérale et la grille de terminaux.
struct RootView: View {
    let layouts: LayoutStore
    let hosts: HostStore

    @State private var state = AppState()
    @State private var columnVisibility = NavigationSplitViewVisibility.all
    @State private var isNamingLayout = false
    @State private var layoutName = ""

    var body: some View {
        NavigationSplitView(columnVisibility: $columnVisibility) {
            SidebarView(state: state, layouts: layouts, hosts: hosts)
                .navigationSplitViewColumnWidth(min: 200, ideal: 230, max: 340)
        } detail: {
            GridView(state: state, hosts: hosts)
                .background(Color(nsColor: .underPageBackgroundColor))
        }
        .frame(minWidth: 760, minHeight: 440)
        .focusedSceneValue(\.appState, state)
        .focusedSceneValue(\.layoutSaveRequest, LayoutSaveRequest {
            layoutName = "Disposition \(layouts.layouts.count + 1)"
            isNamingLayout = true
        })
        .sheet(isPresented: $isNamingLayout) {
            NameSheet(title: "Enregistrer la disposition", name: $layoutName) { name in
                Task { await layouts.save(state.layout, named: name) }
            }
        }
        .onAppear {
            state.hosts = hosts
            state.bootstrap()
            // Le terminal ne peut devenir premier répondant qu'une fois la fenêtre en place.
            DispatchQueue.main.async {
                if let cell = state.focusedCell { state.sessions[cell]?.focus() }
            }
        }
        .onDisappear { state.shutdown() }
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

struct FocusedLayoutSaveKey: FocusedValueKey {
    typealias Value = LayoutSaveRequest
}

extension FocusedValues {
    var layoutSaveRequest: LayoutSaveRequest? {
        get { self[FocusedLayoutSaveKey.self] }
        set { self[FocusedLayoutSaveKey.self] = newValue }
    }
}
