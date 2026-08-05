import Foundation
import Testing
@testable import Termix

@Suite("Géométrie de grille")
struct GridGeometryTests {

    /// Colonne gauche pleine hauteur, deux cellules empilées à droite.
    private func splitLayout() throws -> (layout: GridLayout, left: UUID, topRight: UUID, bottomRight: UUID) {
        var layout = GridLayout.single()
        let left = layout.cells[0].id
        let first = try #require(GridEngine.split(layout, cell: left, axis: .columns))
        layout = first.layout
        let second = try #require(GridEngine.split(layout, cell: first.newCell, axis: .rows))
        return (second.layout, left, first.newCell, second.newCell)
    }

    // MARK: - Séparateurs

    @Test("Une grille d'une cellule n'a aucun séparateur")
    func noDividersOnSingleCell() {
        #expect(GridEngine.dividers(in: .single()).isEmpty)
    }

    @Test("Un séparateur par arête de cellule tombant sur une frontière")
    func dividerPerEdge() throws {
        let grid = try splitLayout()
        let dividers = GridEngine.dividers(in: grid.layout)

        // Frontière verticale : deux segments, un par cellule de droite. Frontière horizontale :
        // un seul segment, celui de la cellule haut-droite. La colonne de gauche traverse la
        // frontière horizontale et ne doit donc pas être barrée.
        let vertical = dividers.filter { $0.axis == .columns }
        let horizontal = dividers.filter { $0.axis == .rows }
        #expect(vertical.count == 1)
        #expect(horizontal.count == 1)
        #expect(vertical.allSatisfy { $0.position.isApprox(0.5) })
        #expect(horizontal.first?.anchor == grid.topRight)
    }

    @Test("Le segment horizontal ne couvre que la moitié droite")
    func horizontalDividerSpansOnlyItsCell() throws {
        let grid = try splitLayout()
        let horizontal = try #require(GridEngine.dividers(in: grid.layout).first { $0.axis == .rows })
        #expect(horizontal.crossStart.isApprox(0.5))
        #expect(horizontal.crossExtent.isApprox(0.5))
    }

    @Test("Aucun séparateur sur le bord extérieur de la grille")
    func noDividerOnOuterEdge() {
        let dividers = GridEngine.dividers(in: .quad())
        #expect(dividers.allSatisfy { $0.position > 0 && $0.position < 1 })
        // 2×2 : deux segments verticaux (un par ligne) et deux horizontaux (un par colonne).
        #expect(dividers.filter { $0.axis == .columns }.count == 2)
        #expect(dividers.filter { $0.axis == .rows }.count == 2)
    }

    @Test("Chaque séparateur a un identifiant distinct")
    func dividerIDsAreUnique() {
        let dividers = GridEngine.dividers(in: .quad())
        #expect(Set(dividers.map(\.id)).count == dividers.count)
    }

    // MARK: - Navigation

    @Test("Déplacement du focus vers un voisin direct")
    func neighbourInEachDirection() {
        let layout = GridLayout.quad()
        let topLeft = layout.cells[0].id
        let topRight = layout.cells[1].id
        let bottomLeft = layout.cells[2].id

        #expect(GridEngine.neighbour(in: layout, of: topLeft, direction: .right) == topRight)
        #expect(GridEngine.neighbour(in: layout, of: topLeft, direction: .down) == bottomLeft)
        #expect(GridEngine.neighbour(in: layout, of: topRight, direction: .left) == topLeft)
        #expect(GridEngine.neighbour(in: layout, of: bottomLeft, direction: .up) == topLeft)
    }

    @Test("Pas de voisin au bord de la grille")
    func noNeighbourAtEdge() {
        let layout = GridLayout.quad()
        let topLeft = layout.cells[0].id
        #expect(GridEngine.neighbour(in: layout, of: topLeft, direction: .left) == nil)
        #expect(GridEngine.neighbour(in: layout, of: topLeft, direction: .up) == nil)
    }

    @Test("Face à deux voisins, celui qui recouvre le plus l'emporte")
    func neighbourPrefersLargestOverlap() throws {
        // Colonne gauche pleine hauteur face à deux cellules empilées : partir de la gauche vers
        // la droite doit mener à la cellule du haut, qui commence à la même ligne.
        let grid = try splitLayout()
        #expect(GridEngine.neighbour(in: grid.layout, of: grid.left, direction: .right) == grid.topRight)
        #expect(GridEngine.neighbour(in: grid.layout, of: grid.topRight, direction: .left) == grid.left)
        #expect(GridEngine.neighbour(in: grid.layout, of: grid.bottomRight, direction: .left) == grid.left)
        #expect(GridEngine.neighbour(in: grid.layout, of: grid.topRight, direction: .down) == grid.bottomRight)
    }

    @Test("Cellule inconnue : aucun voisin")
    func unknownCellHasNoNeighbour() {
        #expect(GridEngine.neighbour(in: .quad(), of: UUID(), direction: .right) == nil)
    }
}

// MARK: - Utilitaires

private extension GridLayout {
    static func quad() -> GridLayout {
        GridLayout(
            name: "2×2",
            columns: [0.5, 0.5],
            rows: [0.5, 0.5],
            cells: [
                GridCell(col: 0, row: 0),
                GridCell(col: 1, row: 0),
                GridCell(col: 0, row: 1),
                GridCell(col: 1, row: 1),
            ]
        )
    }
}

private extension Double {
    func isApprox(_ other: Double, tolerance: Double = 1e-9) -> Bool {
        abs(self - other) <= tolerance
    }
}
