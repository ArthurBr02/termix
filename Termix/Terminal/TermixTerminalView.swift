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

    override func mouseDown(with event: NSEvent) {
        onMouseDown?()
        super.mouseDown(with: event)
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
