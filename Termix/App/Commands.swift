import SwiftUI

/// Menus et raccourcis de l'application.
///
/// Le contenu grandit avec les jalons ; on garde ici la structure pour que les raccourcis restent
/// déclarés à un seul endroit plutôt que dispersés dans les vues.
struct TermixCommands: Commands {
    var body: some Commands {
        // macOS place déjà « Nouvelle fenêtre » via WindowGroup ; on retire l'entrée « Nouveau »
        // générique qui n'a pas de sens ici.
        CommandGroup(replacing: .newItem) {
            Button("Nouvelle fenêtre") {
                NSApp.sendAction(#selector(NSResponder.newWindowForTab(_:)), to: nil, from: nil)
            }
            .keyboardShortcut("n", modifiers: .command)
        }
    }
}
