import SwiftUI

/// Constantes de rendu de la grille.
enum GridMetrics {
    /// Espace entre deux panes ; c'est aussi la zone où vit le séparateur.
    static let gutter: CGFloat = 8
    /// Zone sensible à la souris autour d'un séparateur, plus large que le trait.
    static let dividerHitSize: CGFloat = 10
    /// Taille minimale d'un pane, en points. ≈ 20 colonnes et 4 lignes de texte — en dessous, un
    /// terminal n'affiche plus rien d'exploitable.
    static let minimumPaneWidth: CGFloat = 180
    static let minimumPaneHeight: CGFloat = 80

    static func minimumExtent(on axis: GridAxis, in size: CGSize) -> Double {
        switch axis {
        case .columns: size.width > 0 ? minimumPaneWidth / size.width : 0
        case .rows: size.height > 0 ? minimumPaneHeight / size.height : 0
        }
    }
}

/// Rendu de la grille : les panes à leur place, et les séparateurs déplaçables entre eux.
struct GridView: View {
    let state: AppState
    let hosts: HostStore

    var body: some View {
        GeometryReader { proxy in
            let size = proxy.size
            ZStack(alignment: .topLeading) {
                ForEach(state.visibleCells) { cell in
                    let frame = frame(of: cell, in: size)
                    TerminalPaneView(cell: cell, state: state, hosts: hosts)
                        .frame(width: frame.width, height: frame.height)
                        .position(x: frame.midX, y: frame.midY)
                }

                if !state.isZoomed {
                    ForEach(GridEngine.dividers(in: state.layout)) { divider in
                        GridDividerView(divider: divider, state: state, containerSize: size)
                    }
                }
            }
        }
        .padding(GridMetrics.gutter / 2)
    }

    /// Rectangle d'un pane, gouttière déduite.
    private func frame(of cell: GridCell, in size: CGSize) -> CGRect {
        guard !state.isZoomed else {
            return CGRect(origin: .zero, size: size)
        }
        let fractions = state.layout.fractionalFrame(of: cell)
        return CGRect(
            x: fractions.x * size.width + GridMetrics.gutter / 2,
            y: fractions.y * size.height + GridMetrics.gutter / 2,
            width: max(0, fractions.width * size.width - GridMetrics.gutter),
            height: max(0, fractions.height * size.height - GridMetrics.gutter)
        )
    }
}
