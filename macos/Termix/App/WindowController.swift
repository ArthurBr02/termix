import AppKit
import SwiftUI

/// Réglages d'onglets natifs partagés par toutes les fenêtres de workspace.
///
/// SwiftUI ne donne pas la main sur `NSWindow.tabbingIdentifier` : sans intervention, chaque
/// `WindowGroup` ouvre une fenêtre flottante indépendante. On redescend donc au niveau AppKit
/// (spike J0 du plan) plutôt que d'attendre une API SwiftUI qui n'existe pas.
enum WindowTabbing {
    /// Identifiant commun : deux fenêtres ne peuvent être regroupées que s'il est identique.
    static let workspaceIdentifier = "fr.termix.window.workspace"
}

/// Vue-fantôme qui attrape la `NSWindow` hôte pour la configurer.
///
/// `makeNSView` s'exécute avant l'insertion dans la hiérarchie : la fenêtre n'est donc pas encore
/// disponible. On attend `viewDidMoveToWindow` plutôt que de sonder `NSApp.windows`, qui donnerait
/// la mauvaise fenêtre dès qu'il y en a plusieurs.
struct WindowConfigurator: NSViewRepresentable {
    let tabbingIdentifier: String

    func makeNSView(context: Context) -> NSView {
        let view = WindowAttachView()
        view.onAttach = { window in
            NSWindow.allowsAutomaticWindowTabbing = true
            window.tabbingIdentifier = tabbingIdentifier
            window.tabbingMode = .preferred
            window.titlebarAppearsTransparent = false
        }
        return view
    }

    func updateNSView(_ nsView: NSView, context: Context) {}
}

private final class WindowAttachView: NSView {
    var onAttach: ((NSWindow) -> Void)?

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        guard let window else { return }
        onAttach?(window)
    }
}
