import AppKit
import SwiftUI

/// Menus et raccourcis de l'application.
///
/// Tous les raccourcis vivent ici : dispersés dans les vues, ils finissent par se contredire.
/// Les commandes agissent sur la fenêtre active via `@FocusedValue`, jamais sur un singleton.
struct TermixCommands: Commands {
    @FocusedValue(\.appState) private var state
    @FocusedValue(\.layoutSaveRequest) private var saveLayout

    var body: some Commands {
        // macOS fournit déjà « Nouvelle fenêtre » via le WindowGroup ; l'entrée « Nouveau »
        // générique n'a pas de sens ici.
        CommandGroup(replacing: .newItem) {
            Button("Nouvelle fenêtre") {
                NSApp.sendAction(#selector(NSResponder.newWindowForTab(_:)), to: nil, from: nil)
            }
            .keyboardShortcut("n", modifiers: .command)
        }

        CommandMenu("Pane") {
            // `CommandMenu` n'expose pas `disabled` : on désactive le contenu en bloc.
            Group {
                Button("Scinder verticalement") { split(.columns) }
                    .keyboardShortcut("d", modifiers: .command)
                Button("Scinder horizontalement") { split(.rows) }
                    .keyboardShortcut("d", modifiers: [.command, .shift])

                Divider()

                Button(state?.isZoomed == true ? "Réduire le pane" : "Zoomer le pane") {
                    state?.toggleZoom()
                }
                .keyboardShortcut(.return, modifiers: .command)

                Button("Fermer le pane") {
                    guard let state, let cell = state.focusedCell else { return }
                    state.close(cell)
                }
                .keyboardShortcut("w", modifiers: .command)

                Divider()

                Button("Pane à gauche") { state?.moveFocus(.left) }
                    .keyboardShortcut(.leftArrow, modifiers: [.command, .option])
                Button("Pane à droite") { state?.moveFocus(.right) }
                    .keyboardShortcut(.rightArrow, modifiers: [.command, .option])
                Button("Pane au-dessus") { state?.moveFocus(.up) }
                    .keyboardShortcut(.upArrow, modifiers: [.command, .option])
                Button("Pane en dessous") { state?.moveFocus(.down) }
                    .keyboardShortcut(.downArrow, modifiers: [.command, .option])
            }
            .disabled(state == nil)
        }

        CommandGroup(after: .saveItem) {
            Button("Enregistrer la disposition…") { saveLayout?.perform() }
                .keyboardShortcut("s", modifiers: .command)
                .disabled(saveLayout == nil)
        }

        CommandGroup(after: .textEditing) {
            Button("Rechercher dans le pane…") {
                guard let state, let cell = state.focusedCell else { return }
                state.sessions[cell]?.showFindBar()
            }
            .keyboardShortcut("f", modifiers: .command)
            .disabled(state == nil)
        }
    }

    private func split(_ axis: GridAxis) {
        guard let state, let cell = state.focusedCell else { return }
        state.split(cell, axis: axis)
    }
}
