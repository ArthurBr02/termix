import SwiftUI

@main
struct TermixApp: App {
    /// Dispositions et hôtes sont partagés par toutes les fenêtres, contrairement à l'état de
    /// grille, qui est propre à chacune.
    @State private var layouts = LayoutStore()
    @State private var hosts = HostStore()

    var body: some Scene {
        WindowGroup {
            RootView(layouts: layouts, hosts: hosts)
                // Chaque fenêtre de workspace partage le même identifiant d'onglet : c'est ce qui
                // autorise macOS à les regrouper en onglets natifs (voir WindowConfigurator).
                .background(WindowConfigurator(tabbingIdentifier: WindowTabbing.workspaceIdentifier))
                .task {
                    await layouts.load()
                    await hosts.load()
                }
        }
        .commands { TermixCommands() }
    }
}
