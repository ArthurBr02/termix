import Foundation
import Testing
@testable import Termix

@Suite("GridEngine")
struct GridEngineTests {

    // MARK: - Validation

    @Test("Une grille d'une cellule est valide")
    func singleIsValid() throws {
        try GridEngine.validate(.single())
    }

    @Test("Une grille 2×2 canonique est valide")
    func quadIsValid() throws {
        try GridEngine.validate(.quad())
    }

    @Test("Recouvrement détecté")
    func overlapRejected() {
        var layout = GridLayout.quad()
        layout.cells[1].col = 0
        #expect(throws: GridLayoutError.overlappingCells(col: 0, row: 0)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Emplacement non couvert détecté")
    func gapRejected() {
        var layout = GridLayout.quad()
        layout.cells.removeLast()
        #expect(throws: GridLayoutError.uncoveredSlot(col: 1, row: 1)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Fractions ne sommant pas à 1")
    func badSumRejected() {
        var layout = GridLayout.quad()
        layout.columns = [0.5, 0.4]
        #expect(throws: GridLayoutError.tracksDoNotSumToOne(axis: .columns, sum: 0.9)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Piste de fraction nulle")
    func zeroTrackRejected() {
        var layout = GridLayout.quad()
        layout.columns = [1, 0]
        #expect(throws: GridLayoutError.nonPositiveTrack(axis: .columns, index: 1, value: 0)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Cellule hors bornes")
    func outOfBoundsRejected() {
        var layout = GridLayout.single()
        layout.cells[0].colSpan = 2
        #expect(throws: GridLayoutError.cellOutOfBounds(cellID: layout.cells[0].id, axis: .columns)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Identifiant en double")
    func duplicateIDRejected() {
        var layout = GridLayout.quad()
        layout.cells[1].id = layout.cells[0].id
        #expect(throws: GridLayoutError.duplicateCellID(layout.cells[0].id)) {
            try GridEngine.validate(layout)
        }
    }

    @Test("Frontière que personne n'utilise")
    func redundantBoundaryRejected() {
        // Deux colonnes, mais une seule cellule les traversant : la frontière est invisible.
        let layout = GridLayout(
            name: "redondante",
            columns: [0.5, 0.5],
            rows: [1],
            cells: [GridCell(col: 0, row: 0, colSpan: 2)]
        )
        #expect(throws: GridLayoutError.redundantTrackBoundary(axis: .columns, boundary: 1)) {
            try GridEngine.validate(layout)
        }
    }

    // MARK: - Scission

    @Test("Scinder en colonnes coupe la cellule en deux moitiés", arguments: GridAxis.allCases)
    func splitHalves(axis: GridAxis) throws {
        let layout = GridLayout.single()
        let source = layout.cells[0].id
        let result = try #require(GridEngine.split(layout, cell: source, axis: axis))

        try GridEngine.validate(result.layout)
        #expect(result.layout.cells.count == 2)
        #expect(result.layout.tracks(on: axis) == [0.5, 0.5])

        let original = try #require(result.layout[source])
        let created = try #require(result.layout[result.newCell])
        #expect(result.layout.extent(of: original, on: axis).isApprox(0.5))
        #expect(result.layout.extent(of: created, on: axis).isApprox(0.5))
    }

    @Test("La nouvelle cellule apparaît après l'ancienne")
    func splitPlacesNewCellAfter() throws {
        let layout = GridLayout.single()
        let result = try #require(GridEngine.split(layout, cell: layout.cells[0].id, axis: .columns))
        let created = try #require(result.layout[result.newCell])
        #expect(created.col == 1)
    }

    @Test("Scinder une cellule d'une grille 2×2 ne déplace aucune autre cellule")
    func splitPreservesNeighbourGeometry() throws {
        // Cas que l'algorithme du plan initial ratait : la cellule qui se termine sur la frontière
        // d'insertion mais vit sur d'autres lignes doit reprendre la piste insérée, sinon elle
        // rétrécit et laisse un trou. Voir le journal de progress.md.
        let layout = GridLayout.quad()
        let target = layout.cells[0].id
        let before = layout.frames()

        let result = try #require(GridEngine.split(layout, cell: target, axis: .columns))
        try GridEngine.validate(result.layout)

        let after = result.layout.frames()
        for (id, frame) in before where id != target {
            let moved = try #require(after[id])
            #expect(moved.isApprox(frame), "la cellule \(id) a bougé : \(frame) → \(moved)")
        }
    }

    @Test("Scission enchaînée : colonne de gauche pleine hauteur")
    func splitBuildsFullHeightColumn() throws {
        // Scénario de recette J1 : une cellule, scission verticale, puis scission horizontale de
        // la moitié droite. La gauche doit couvrir les deux lignes.
        var layout = GridLayout.single()
        let left = layout.cells[0].id

        let first = try #require(GridEngine.split(layout, cell: left, axis: .columns))
        layout = first.layout
        let second = try #require(GridEngine.split(layout, cell: first.newCell, axis: .rows))
        layout = second.layout
        try GridEngine.validate(layout)

        let leftCell = try #require(layout[left])
        #expect(leftCell.rowSpan == 2)
        #expect(layout.height(of: leftCell).isApprox(1))
        #expect(layout.width(of: leftCell).isApprox(0.5))
        #expect(layout.cells.count == 3)
    }

    @Test("Scinder une cellule inconnue ne fait rien")
    func splitUnknownCell() {
        #expect(GridEngine.split(.single(), cell: UUID(), axis: .columns) == nil)
    }

    // MARK: - Fermeture

    @Test("Le voisin de gauche est prioritaire")
    func closePrefersLeftNeighbour() throws {
        var layout = GridLayout.single()
        let left = layout.cells[0].id
        let split = try #require(GridEngine.split(layout, cell: left, axis: .columns))
        layout = split.layout

        guard case let .removed(result, _) = GridEngine.close(layout, cell: split.newCell) else {
            Issue.record("la cellule aurait dû être absorbée")
            return
        }
        try GridEngine.validate(result)
        #expect(result.cells.count == 1)
        #expect(result.cells[0].id == left)
        #expect(result.columns == [1])
    }

    @Test("À défaut de voisin à gauche, celui de droite absorbe")
    func closeFallsBackToRightNeighbour() throws {
        var layout = GridLayout.single()
        let left = layout.cells[0].id
        let split = try #require(GridEngine.split(layout, cell: left, axis: .columns))
        layout = split.layout

        guard case let .removed(result, _) = GridEngine.close(layout, cell: left) else {
            Issue.record("la cellule aurait dû être absorbée")
            return
        }
        try GridEngine.validate(result)
        #expect(result.cells.map(\.id) == [split.newCell])
        #expect(result.cells[0].col == 0)
    }

    @Test("Fermer laisse la place vacante quand aucun voisin ne colle exactement")
    func closeVacatesWhenNoExactNeighbour() throws {
        // Colonne gauche pleine hauteur, deux cellules à droite : fermer la droite haute
        // n'a pas de voisin partageant exactement son arête.
        var layout = GridLayout.single()
        let first = try #require(GridEngine.split(layout, cell: layout.cells[0].id, axis: .columns))
        layout = first.layout
        let second = try #require(GridEngine.split(layout, cell: first.newCell, axis: .rows))
        layout = second.layout

        // La cellule haut-droite a pour voisins : à gauche une cellule deux fois plus haute,
        // en bas une cellule de même largeur — donc absorbable par le bas, pas par la gauche.
        guard case let .removed(result, _) = GridEngine.close(layout, cell: first.newCell) else {
            Issue.record("le voisin du bas aurait dû absorber la cellule")
            return
        }
        try GridEngine.validate(result)
        #expect(result.cells.count == 2)
        #expect(result.rows == [1])
    }

    @Test("Fermer la dernière cellule est refusé")
    func closeLastCellVacates() {
        let layout = GridLayout.single()
        #expect(GridEngine.close(layout, cell: layout.cells[0].id) == .vacated)
    }

    @Test("Fermer une cellule inconnue ne fait rien")
    func closeUnknownCell() {
        #expect(GridEngine.close(.quad(), cell: UUID()) == .vacated)
    }

    @Test("Une pile de trois cellules se referme sans trou, dans n'importe quel ordre")
    func closeRepeatedlyKeepsInvariants() throws {
        for victim in 0..<3 {
            var layout = GridLayout.single()
            let a = layout.cells[0].id
            let firstSplit = try #require(GridEngine.split(layout, cell: a, axis: .rows))
            layout = firstSplit.layout
            let secondSplit = try #require(GridEngine.split(layout, cell: firstSplit.newCell, axis: .rows))
            layout = secondSplit.layout
            try GridEngine.validate(layout)

            let ids = [a, firstSplit.newCell, secondSplit.newCell]
            guard case let .removed(result, _) = GridEngine.close(layout, cell: ids[victim]) else {
                Issue.record("la cellule \(victim) aurait dû être absorbée")
                return
            }
            try GridEngine.validate(result)
            #expect(result.cells.count == 2)
            #expect(result.rows.count == 2)
        }
    }

    // MARK: - Redimensionnement

    @Test("Déplacer un séparateur transfère la fraction d'une piste à l'autre")
    func resizeTransfersFraction() throws {
        let layout = GridLayout.quad()
        let result = GridEngine.resize(layout, axis: .columns, boundary: 1, delta: 0.2, minimumExtent: 0.05)
        try GridEngine.validate(result)
        #expect(result.columns[0].isApprox(0.7))
        #expect(result.columns[1].isApprox(0.3))
        #expect(result.rows == layout.rows)
    }

    @Test("Le déplacement est écrêté par la taille minimale")
    func resizeClampsToMinimum() throws {
        let layout = GridLayout.quad()
        let result = GridEngine.resize(layout, axis: .columns, boundary: 1, delta: 10, minimumExtent: 0.2)
        try GridEngine.validate(result)
        #expect(result.columns[1].isApprox(0.2))
        #expect(result.columns[0].isApprox(0.8))
    }

    @Test("L'écrêtage joue aussi dans le sens négatif")
    func resizeClampsNegative() throws {
        let layout = GridLayout.quad()
        let result = GridEngine.resize(layout, axis: .columns, boundary: 1, delta: -10, minimumExtent: 0.3)
        try GridEngine.validate(result)
        #expect(result.columns[0].isApprox(0.3))
        #expect(result.columns[1].isApprox(0.7))
    }

    @Test("Une cellule qui traverse la frontière n'impose pas de contrainte")
    func resizeIgnoresSpanningCells() throws {
        // La cellule du haut couvre les deux colonnes : elle garde sa taille quoi qu'il arrive.
        let layout = GridLayout(
            name: "T",
            columns: [0.5, 0.5],
            rows: [0.5, 0.5],
            cells: [
                GridCell(col: 0, row: 0, colSpan: 2),
                GridCell(col: 0, row: 1),
                GridCell(col: 1, row: 1),
            ]
        )
        try GridEngine.validate(layout)
        let result = GridEngine.resize(layout, axis: .columns, boundary: 1, delta: 0.25, minimumExtent: 0.1)
        try GridEngine.validate(result)
        #expect(result.columns[0].isApprox(0.75))
    }

    @Test("Frontière hors bornes : aucun effet", arguments: [0, 1, 2, -1])
    func resizeOutOfRange(boundary: Int) {
        let layout = GridLayout.single()
        #expect(GridEngine.resize(layout, axis: .columns, boundary: boundary, delta: 0.1, minimumExtent: 0) == layout)
    }

    // MARK: - Forme canonique

    @Test("Les pistes que plus personne ne délimite fusionnent")
    func canonicalizeMergesUnusedTracks() throws {
        let layout = GridLayout(
            name: "redondante",
            columns: [0.25, 0.25, 0.5],
            rows: [1],
            cells: [GridCell(col: 0, row: 0, colSpan: 2), GridCell(col: 2, row: 0)]
        )
        let result = GridEngine.canonicalized(layout)
        try GridEngine.validate(result)
        #expect(result.columns.count == 2)
        #expect(result.columns[0].isApprox(0.5))
        #expect(result.cells[0].colSpan == 1)
        #expect(result.cells[1].col == 1)
    }

    // MARK: - Propriétés sur séquences aléatoires

    @Test("Mille opérations aléatoires conservent tous les invariants")
    func randomOperationsKeepInvariants() throws {
        var random = SplitMix64(seed: 0x5EED_1234_ABCD_0001)

        for run in 0..<40 {
            var layout = GridLayout.single(name: "aléatoire \(run)")
            for step in 0..<25 {
                let cell = layout.cells[Int(random.next(upperBound: UInt64(layout.cells.count)))]
                let axis: GridAxis = random.next(upperBound: 2) == 0 ? .columns : .rows

                switch random.next(upperBound: 10) {
                case 0..<5:
                    if let result = GridEngine.split(layout, cell: cell.id, axis: axis) {
                        layout = result.layout
                    }
                case 5..<8:
                    if case let .removed(result, _) = GridEngine.close(layout, cell: cell.id) {
                        layout = result
                    }
                default:
                    let boundary = Int(random.next(upperBound: UInt64(layout.tracks(on: axis).count)))
                    let delta = (Double(random.next(upperBound: 2001)) - 1000) / 5000
                    layout = GridEngine.resize(
                        layout, axis: axis, boundary: boundary, delta: delta, minimumExtent: 0.02
                    )
                }

                do {
                    try GridEngine.validate(layout)
                } catch {
                    Issue.record("run \(run), étape \(step) : \(error)")
                    return
                }

                // La somme des surfaces des cellules couvre exactement la surface disponible.
                let area = layout.cells.reduce(0.0) { $0 + layout.width(of: $1) * layout.height(of: $1) }
                #expect(area.isApprox(1, tolerance: 1e-9), "run \(run), étape \(step) : surface \(area)")
            }
        }
    }
}

// MARK: - Utilitaires de test

private extension GridLayout {
    /// Grille 2×2 canonique, cellules dans l'ordre (0,0), (1,0), (0,1), (1,1).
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

    func frames() -> [UUID: Frame] {
        Dictionary(uniqueKeysWithValues: cells.map { cell in
            let frame = fractionalFrame(of: cell)
            return (cell.id, Frame(x: frame.x, y: frame.y, width: frame.width, height: frame.height))
        })
    }
}

private struct Frame: Equatable, CustomStringConvertible {
    var x, y, width, height: Double

    func isApprox(_ other: Frame, tolerance: Double = 1e-9) -> Bool {
        x.isApprox(other.x, tolerance: tolerance)
            && y.isApprox(other.y, tolerance: tolerance)
            && width.isApprox(other.width, tolerance: tolerance)
            && height.isApprox(other.height, tolerance: tolerance)
    }

    var description: String {
        String(format: "(%.4f, %.4f, %.4f × %.4f)", x, y, width, height)
    }
}

private extension Double {
    func isApprox(_ other: Double, tolerance: Double = 1e-9) -> Bool {
        abs(self - other) <= tolerance
    }
}

/// Générateur déterministe : un test de propriété qui échoue doit pouvoir être rejoué à l'identique.
private struct SplitMix64 {
    private var state: UInt64

    init(seed: UInt64) { state = seed }

    mutating func next() -> UInt64 {
        state &+= 0x9E37_79B9_7F4A_7C15
        var z = state
        z = (z ^ (z >> 30)) &* 0xBF58_476D_1CE4_E5B9
        z = (z ^ (z >> 27)) &* 0x94D0_49BB_1331_11EB
        return z ^ (z >> 31)
    }

    mutating func next(upperBound: UInt64) -> UInt64 {
        upperBound == 0 ? 0 : next() % upperBound
    }
}
