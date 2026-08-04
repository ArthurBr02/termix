import SwiftUI

/// Un pane : son en-tête et son terminal, ou un lanceur si la cellule a été vidée.
struct TerminalPaneView: View {
    let cell: GridCell
    let state: AppState

    private var session: LocalSession? { state.sessions[cell.id] }
    private var isFocused: Bool { state.focusedCell == cell.id }

    var body: some View {
        VStack(spacing: 0) {
            header
            Divider()
            content
        }
        .background(Color(nsColor: .textBackgroundColor))
        .clipShape(.rect(cornerRadius: 6))
        .overlay {
            RoundedRectangle(cornerRadius: 6)
                .strokeBorder(isFocused ? Color.accentColor : Color(nsColor: .separatorColor),
                              lineWidth: isFocused ? 2 : 1)
        }
        .contentShape(.rect)
        .onTapGesture { state.focus(cell.id) }
    }

    // MARK: - En-tête

    private var header: some View {
        HStack(spacing: 6) {
            Text(session?.displayTitle ?? "cellule vide")
                .font(.system(size: 11, weight: .medium))
                .lineLimit(1)
                .truncationMode(.head)
                .foregroundStyle(isFocused ? .primary : .secondary)
                .help(session?.displayPath ?? "")

            if case .exited = session?.state {
                Text("terminé")
                    .font(.system(size: 10))
                    .foregroundStyle(.orange)
            }

            Spacer(minLength: 4)

            if state.isZoomed {
                Image(systemName: "arrow.down.right.and.arrow.up.left")
                    .font(.system(size: 9))
                    .foregroundStyle(.secondary)
                    .help("Pane zoomé — Cmd+Entrée pour revenir à la grille")
            }

            paneButton("rectangle.split.2x1", help: "Scinder verticalement") {
                state.split(cell.id, axis: .columns)
            }
            paneButton("rectangle.split.1x2", help: "Scinder horizontalement") {
                state.split(cell.id, axis: .rows)
            }
            paneButton("xmark", help: "Fermer le pane") {
                state.close(cell.id)
            }
        }
        .padding(.horizontal, 8)
        .frame(height: 24)
        .background(isFocused ? Color.accentColor.opacity(0.12) : Color(nsColor: .windowBackgroundColor))
    }

    private func paneButton(_ symbol: String, help: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 9, weight: .semibold))
        }
        .buttonStyle(.plain)
        .foregroundStyle(.secondary)
        .help(help)
    }

    // MARK: - Contenu

    @ViewBuilder
    private var content: some View {
        if let session {
            TerminalHostView(session: session)
        } else {
            launcher
        }
    }

    /// Cellule vidée par une fermeture que la géométrie n'a pas permis d'absorber.
    private var launcher: some View {
        VStack(spacing: 10) {
            Image(systemName: "terminal")
                .font(.system(size: 22))
                .foregroundStyle(.tertiary)
            Button("Nouveau shell local") {
                state.startShell(in: cell.id)
                state.focus(cell.id)
            }
            .controlSize(.small)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}

/// Insère la `NSView` de SwiftTerm dans la hiérarchie SwiftUI.
///
/// La vue vient de la session et n'est jamais recréée ici : c'est ce qui fait survivre le shell aux
/// reconstructions de l'arbre SwiftUI.
private struct TerminalHostView: NSViewRepresentable {
    let session: LocalSession

    func makeNSView(context: Context) -> TermixTerminalView {
        session.view
    }

    func updateNSView(_ view: TermixTerminalView, context: Context) {}
}
