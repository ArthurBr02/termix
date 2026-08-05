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

    /// Appelé avec ce que l'utilisateur vient de taper, avant que ça parte dans le processus.
    /// Renvoyer `false` retient la frappe — c'est ainsi qu'une commande dangereuse attend sa
    /// confirmation, la ligne restant à l'écran pour être corrigée ou validée.
    var onUserInput: ((ArraySlice<UInt8>) -> Bool)?

    /// Vrai le temps d'un envoi venu de Termix lui-même.
    private var isForwarding = false

    /// Point de passage unique de tout ce qui va vers le processus : clavier, collage, et les
    /// rapports de souris. C'est le seul endroit où la diffusion et le contrôle des commandes
    /// dangereuses peuvent voir la frappe telle que l'utilisateur l'a faite.
    override func send(source: TerminalView, data: ArraySlice<UInt8>) {
        if !isForwarding, let onUserInput, !onUserInput(data) { return }
        super.send(source: source, data: data)
    }

    /// Envoi décidé par Termix — diffusion, snippet, commande confirmée. Il court-circuite
    /// l'interception : le repasser dedans le ferait rediffuser, ou revérifier ce qui vient
    /// justement d'être confirmé.
    func forward(_ bytes: ArraySlice<UInt8>) {
        isForwarding = true
        send(data: bytes)
        isForwarding = false
    }

    func forward(text: String) {
        let bytes = [UInt8](text.utf8)
        forward(bytes[...])
    }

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
