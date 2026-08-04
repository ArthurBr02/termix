import SwiftUI

/// Contenu d'une fenêtre de workspace : la grille de terminaux.
struct RootView: View {
    @State private var state = AppState()

    var body: some View {
        GridView(state: state)
            .frame(minWidth: 640, minHeight: 400)
            .background(Color(nsColor: .underPageBackgroundColor))
            .focusedSceneValue(\.appState, state)
            .onAppear {
                state.bootstrap()
                // Le terminal n'est premier répondant qu'une fois la fenêtre en place.
                DispatchQueue.main.async {
                    if let cell = state.focusedCell { state.sessions[cell]?.focus() }
                }
            }
            .onDisappear { state.shutdown() }
    }
}
