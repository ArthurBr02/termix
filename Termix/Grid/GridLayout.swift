import Foundation

/// Axe de pistes manipulé par une opération de grille.
///
/// Le nom désigne le tableau de pistes touché, pas la direction visuelle du séparateur — c'est la
/// seule convention qui reste sans ambiguïté quand on parle de « scission verticale ».
/// `.columns` : on insère une colonne, la nouvelle cellule apparaît **à droite**.
/// `.rows` : on insère une ligne, la nouvelle cellule apparaît **en dessous**.
enum GridAxis: String, Codable, Sendable, CaseIterable {
    case columns
    case rows
}

/// Une cellule de la grille, exprimée en indices de pistes façon CSS Grid.
struct GridCell: Codable, Identifiable, Equatable, Hashable, Sendable {
    var id: UUID
    var col: Int
    var row: Int
    var colSpan: Int
    var rowSpan: Int

    init(id: UUID = UUID(), col: Int, row: Int, colSpan: Int = 1, rowSpan: Int = 1) {
        self.id = id
        self.col = col
        self.row = row
        self.colSpan = colSpan
        self.rowSpan = rowSpan
    }

    /// Indice de piste suivant la dernière occupée, à droite.
    var colEnd: Int { col + colSpan }
    /// Indice de piste suivant la dernière occupée, en bas.
    var rowEnd: Int { row + rowSpan }

    func start(on axis: GridAxis) -> Int { axis == .columns ? col : row }
    func span(on axis: GridAxis) -> Int { axis == .columns ? colSpan : rowSpan }
    func end(on axis: GridAxis) -> Int { start(on: axis) + span(on: axis) }
}

/// Disposition réutilisable : des pistes fractionnaires et des cellules qui les occupent.
///
/// `columns` et `rows` sont des fractions de la surface disponible, chacune sommant à 1. Aucune
/// dimension en points n'apparaît ici : la disposition doit survivre à un changement d'écran.
struct GridLayout: Codable, Identifiable, Equatable, Hashable, Sendable {
    var id: UUID
    var name: String
    var columns: [Double]
    var rows: [Double]
    var cells: [GridCell]

    init(id: UUID = UUID(), name: String, columns: [Double], rows: [Double], cells: [GridCell]) {
        self.id = id
        self.name = name
        self.columns = columns
        self.rows = rows
        self.cells = cells
    }

    /// Grille d'une seule cellule occupant tout l'espace.
    static func single(name: String = "Plein écran", id: UUID = UUID(), cellID: UUID = UUID()) -> GridLayout {
        GridLayout(
            id: id,
            name: name,
            columns: [1],
            rows: [1],
            cells: [GridCell(id: cellID, col: 0, row: 0)]
        )
    }

    func tracks(on axis: GridAxis) -> [Double] { axis == .columns ? columns : rows }

    subscript(cellID: UUID) -> GridCell? {
        cells.first { $0.id == cellID }
    }

    /// Fraction de largeur occupée par la cellule.
    func width(of cell: GridCell) -> Double {
        columns[cell.col..<cell.colEnd].reduce(0, +)
    }

    /// Fraction de hauteur occupée par la cellule.
    func height(of cell: GridCell) -> Double {
        rows[cell.row..<cell.rowEnd].reduce(0, +)
    }

    /// Origine et taille en fractions, prêtes à être multipliées par la taille du conteneur.
    func fractionalFrame(of cell: GridCell) -> (x: Double, y: Double, width: Double, height: Double) {
        (
            x: columns[0..<cell.col].reduce(0, +),
            y: rows[0..<cell.row].reduce(0, +),
            width: width(of: cell),
            height: height(of: cell)
        )
    }

    func extent(of cell: GridCell, on axis: GridAxis) -> Double {
        axis == .columns ? width(of: cell) : height(of: cell)
    }
}

/// Violation d'un invariant de grille.
///
/// Chaque cas nomme précisément ce qui est cassé : ces erreurs servent d'abord aux tests, où un
/// message vague coûte cher à diagnostiquer.
enum GridLayoutError: Error, Equatable, CustomStringConvertible {
    case emptyTracks(axis: GridAxis)
    case nonPositiveTrack(axis: GridAxis, index: Int, value: Double)
    case tracksDoNotSumToOne(axis: GridAxis, sum: Double)
    case noCells
    case duplicateCellID(UUID)
    case invalidSpan(cellID: UUID, axis: GridAxis, span: Int)
    case cellOutOfBounds(cellID: UUID, axis: GridAxis)
    case overlappingCells(col: Int, row: Int)
    case uncoveredSlot(col: Int, row: Int)
    case redundantTrackBoundary(axis: GridAxis, boundary: Int)

    var description: String {
        switch self {
        case let .emptyTracks(axis):
            "aucune piste sur l'axe \(axis.rawValue)"
        case let .nonPositiveTrack(axis, index, value):
            "piste \(axis.rawValue)[\(index)] de fraction non strictement positive (\(value))"
        case let .tracksDoNotSumToOne(axis, sum):
            "les pistes \(axis.rawValue) somment à \(sum) au lieu de 1"
        case .noCells:
            "grille sans cellule"
        case let .duplicateCellID(id):
            "identifiant de cellule en double : \(id)"
        case let .invalidSpan(cellID, axis, span):
            "cellule \(cellID) : span \(axis.rawValue) invalide (\(span))"
        case let .cellOutOfBounds(cellID, axis):
            "cellule \(cellID) hors des pistes \(axis.rawValue)"
        case let .overlappingCells(col, row):
            "recouvrement en (\(col), \(row))"
        case let .uncoveredSlot(col, row):
            "emplacement (\(col), \(row)) non couvert"
        case let .redundantTrackBoundary(axis, boundary):
            "frontière \(axis.rawValue) \(boundary) inutilisée : aucune cellule n'y commence"
        }
    }
}
