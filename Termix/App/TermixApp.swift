import SwiftUI

@main
struct TermixApp: App {
    var body: some Scene {
        WindowGroup {
            RootView()
                // Chaque fenêtre de workspace partage le même identifiant d'onglet : c'est ce qui
                // autorise macOS à les regrouper en onglets natifs (voir WindowConfigurator).
                .background(WindowConfigurator(tabbingIdentifier: WindowTabbing.workspaceIdentifier))
        }
        .commands { TermixCommands() }
    }
}
