import SwiftUI

/// Poignée de redimensionnement posée sur un segment de frontière.
struct GridDividerView: View {
    let divider: GridDivider
    let state: AppState
    let containerSize: CGSize

    /// Disposition au moment où le glissement a commencé.
    ///
    /// On rejoue le déplacement complet depuis cette référence à chaque événement, plutôt que
    /// d'appliquer des incréments : `DragGesture` donne une translation cumulée, et accumuler des
    /// deltas ferait dériver la grille dès que l'écrêtage entre en jeu.
    @State private var baseline: GridLayout?
    @State private var isHovering = false

    private var isActive: Bool { isHovering || baseline != nil }

    var body: some View {
        let isVertical = divider.axis == .columns
        let thickness = GridMetrics.dividerHitSize
        let length = crossExtent

        // L'ordre compte : `position` rend la vue plein cadre et n'y place que son contenu. Tout
        // ce qui est accroché **après** vise donc la grille entière — les séparateurs se
        // recouvraient tous, et le dernier de la pile captait le survol et le glissement de
        // n'importe quel point. Survol, curseur et geste restent sur la capsule ; seule la
        // position vient après.
        Rectangle()
            .fill(Color.accentColor.opacity(isActive ? 0.55 : 0))
            .frame(
                width: isVertical ? thickness : length,
                height: isVertical ? length : thickness
            )
            .clipShape(.capsule)
            .contentShape(.capsule)
            .onHover { isHovering = $0 }
            .onContinuousHover { phase in
                // Le curseur de redimensionnement n'existe qu'en AppKit.
                switch phase {
                case .active:
                    (isVertical ? NSCursor.resizeLeftRight : NSCursor.resizeUpDown).set()
                case .ended:
                    NSCursor.arrow.set()
                }
            }
            .gesture(drag(isVertical: isVertical))
            .animation(.easeOut(duration: 0.12), value: isActive)
            .position(x: center.x, y: center.y)
    }

    private func drag(isVertical: Bool) -> some Gesture {
        DragGesture(minimumDistance: 1)
            .onChanged { value in
                let start = baseline ?? state.layout
                if baseline == nil { baseline = start }

                let travel = isVertical ? value.translation.width : value.translation.height
                let total = isVertical ? containerSize.width : containerSize.height
                guard total > 0 else { return }

                state.resize(
                    axis: divider.axis,
                    boundary: divider.boundary,
                    delta: travel / total,
                    minimumExtent: GridMetrics.minimumExtent(on: divider.axis, in: containerSize),
                    from: start
                )
            }
            .onEnded { _ in baseline = nil }
    }

    // MARK: - Géométrie

    private var center: CGPoint {
        let along = divider.position
        let cross = divider.crossStart + divider.crossExtent / 2
        return switch divider.axis {
        case .columns: CGPoint(x: along * containerSize.width, y: cross * containerSize.height)
        case .rows: CGPoint(x: cross * containerSize.width, y: along * containerSize.height)
        }
    }

    /// Longueur du segment, raccourcie de la gouttière pour ne pas déborder sur le séparateur
    /// perpendiculaire au niveau des croisements.
    private var crossExtent: CGFloat {
        let total = divider.axis == .columns ? containerSize.height : containerSize.width
        return max(0, divider.crossExtent * total - GridMetrics.gutter * 2)
    }
}
