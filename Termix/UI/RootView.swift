import SwiftUI

/// Contenu d'une fenêtre de workspace.
///
/// J0 : coquille vide, le temps que la grille et les terminaux arrivent en J1.
struct RootView: View {
    var body: some View {
        ContentUnavailableView(
            "Termix",
            systemImage: "square.split.2x2",
            description: Text("La grille de terminaux arrive au jalon J1.")
        )
        .frame(minWidth: 720, minHeight: 460)
    }
}
