import AppKit
import SwiftUI

/// Menus et raccourcis de l'application.
///
/// Tous les raccourcis vivent ici : dispersés dans les vues, ils finissent par se contredire.
/// Les commandes agissent sur la fenêtre active via `@FocusedValue`, jamais sur un singleton.
struct TermixCommands: Commands {
    @FocusedValue(\.appState) private var state
    @FocusedValue(\.layoutSaveRequest) private var saveLayout
    @FocusedValue(\.workspaceSaveRequest) private var saveWorkspace
    @FocusedValue(\.configImportRequest) private var importConfig
    @FocusedValue(\.configExportRequest) private var exportConfig
    @Environment(\.openWindow) private var openWindow

    var body: some Commands {
        // macOS fournit déjà « Nouvelle fenêtre » via le WindowGroup ; l'entrée « Nouveau »
        // générique n'a pas de sens ici.
        CommandGroup(replacing: .newItem) {
            Button("Nouvel onglet") {
                // Un identifiant neuf ne correspond à aucun workspace enregistré : la fenêtre
                // s'ouvre donc vide. `newWindowForTab` ne convient pas — avec un
                // `WindowGroup(for:)`, personne dans la chaîne de réponse ne l'implémente.
                openWindow(value: UUID())
            }
            .keyboardShortcut("n", modifiers: .command)

            Divider()

            Button("Palette…") { state?.isShowingPalette = true }
                .keyboardShortcut("k", modifiers: .command)
                .disabled(state == nil)

            Divider()

            // Rattachés au groupe « nouveau » et non à `.saveItem` : Termix n'est pas une app à
            // documents, ce groupe-là est vide, et SwiftUI jette silencieusement ce qu'on y
            // accroche — les deux entrées n'apparaissaient nulle part dans le menu.
            Button("Enregistrer le workspace…") { saveWorkspace?.perform() }
                .keyboardShortcut("s", modifiers: [.command, .shift])
                .disabled(saveWorkspace == nil)
            Button("Enregistrer la disposition…") { saveLayout?.perform() }
                .keyboardShortcut("s", modifiers: .command)
                .disabled(saveLayout == nil)

            Divider()

            Button("Exporter la configuration…") { exportConfig?.perform() }
                .disabled(exportConfig == nil)
            Button("Importer une configuration…") { importConfig?.perform() }
                .disabled(importConfig == nil)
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

                Button(state?.broadcaster.isActive == true
                       ? "Arrêter la diffusion de la saisie"
                       : "Diffuser la saisie à tous les panes") {
                    state?.toggleBroadcastToAll()
                }
                .keyboardShortcut("i", modifiers: [.command, .shift])

                Button("Mettre ce pane en écoute") {
                    guard let state, let cell = state.focusedCell else { return }
                    state.toggleBroadcast(cell)
                }
                .keyboardShortcut("i", modifiers: [.command, .option])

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

        CommandGroup(after: .textEditing) {
            Button("Rechercher dans le pane…") {
                guard let state, let cell = state.focusedCell else { return }
                state.sessions[cell]?.showFindBar()
            }
            .keyboardShortcut("f", modifiers: .command)
            .disabled(state == nil)

            Button("Suivi du répertoire distant…") { state?.requestShellIntegration() }
                .disabled(state?.focusedRemoteSessionName == nil)
        }
    }

    private func split(_ axis: GridAxis) {
        guard let state, let cell = state.focusedCell else { return }
        state.split(cell, axis: axis)
    }
}
