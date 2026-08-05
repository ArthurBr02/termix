import AppKit
import SwiftTerm

/// `LocalProcessTerminalView` complété de ce dont la grille a besoin.
final class TermixTerminalView: LocalProcessTerminalView {
    /// Appelé quand l'utilisateur clique dans le terminal.
    ///
    /// SwiftTerm déclare `becomeFirstResponder` en `public override` et non `open` : impossible de
    /// l'intercepter. `mouseDown` est ouvert, et c'est de toute façon le seul chemin par lequel le
    /// focus change sans que l'application en soit déjà l'origine.
    var onMouseDown: (() -> Void)?

    /// Appelé quand la vue entre dans une fenêtre, moment où elle peut enfin devenir premier
    /// répondant. SwiftUI n'insère la `NSView` qu'au cycle de mise à jour suivant : réclamer le
    /// focus avant, depuis l'action qui a créé la session, arrive systématiquement trop tôt.
    var onAttachToWindow: (() -> Void)?

    override func mouseDown(with event: NSEvent) {
        // AppKit ne donne pas le premier répondant sur un simple clic ; sans ça, cliquer dans un
        // pane le met en surbrillance mais les frappes partent ailleurs.
        if window?.firstResponder !== self {
            window?.makeFirstResponder(self)
        }
        onMouseDown?()
        super.mouseDown(with: event)
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window != nil { onAttachToWindow?() }
    }

    /// Ouvre la barre de recherche de SwiftTerm.
    ///
    /// SwiftTerm n'expose pas `showFindBar` : on passe par `performFindPanelAction`, qui est la
    /// voie AppKit standard et attend un `NSMenuItem` dont le `tag` porte l'action voulue.
    func showFindBar() {
        let item = NSMenuItem()
        item.tag = Int(NSFindPanelAction.showFindPanel.rawValue)
        performFindPanelAction(item)
    }
}
