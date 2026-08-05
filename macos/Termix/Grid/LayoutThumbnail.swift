import SwiftUI

/// Aperçu d'une disposition, dessiné depuis le modèle.
///
/// Dessiné et non capturé : une vignette d'écran vieillirait mal (thème, contenu des terminaux,
/// résolution) et coûterait un rendu hors écran à chaque enregistrement.
struct LayoutThumbnail: View {
    let layout: GridLayout
    var lineWidth: CGFloat = 1
    var cornerRadius: CGFloat = 2

    var body: some View {
        Canvas { context, size in
            let inset = lineWidth / 2
            for cell in layout.cells {
                let fraction = layout.fractionalFrame(of: cell)
                let rect = CGRect(
                    x: fraction.x * size.width + inset,
                    y: fraction.y * size.height + inset,
                    width: max(0, fraction.width * size.width - lineWidth),
                    height: max(0, fraction.height * size.height - lineWidth)
                )
                let path = Path(roundedRect: rect, cornerRadius: cornerRadius)
                context.fill(path, with: .color(.secondary.opacity(0.22)))
                context.stroke(path, with: .color(.secondary.opacity(0.55)), lineWidth: lineWidth)
            }
        }
        .accessibilityLabel("Aperçu de \(layout.name) : \(layout.cells.count) panes")
    }
}
