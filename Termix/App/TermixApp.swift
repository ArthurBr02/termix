import SwiftUI

@main
struct TermixApp: App {
    /// Les dispositions sont partagées par toutes les fenêtres, contrairement à l'état de grille.
    @State private var layouts = LayoutStore()

    var body: some Scene {
        WindowGroup {
            RootView(layouts: layouts)
                // Chaque fenêtre de workspace partage le même identifiant d'onglet : c'est ce qui
                // autorise macOS à les regrouper en onglets natifs (voir WindowConfigurator).
                .background(WindowConfigurator(tabbingIdentifier: WindowTabbing.workspaceIdentifier))
                .task { await layouts.load() }
        }
        .commands { TermixCommands() }
    }
}
