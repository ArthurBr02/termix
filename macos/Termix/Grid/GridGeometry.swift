import Foundation

/// Direction de déplacement du focus entre panes.
enum GridDirection: Sendable, CaseIterable {
    case left, right, up, down

    var axis: GridAxis { self == .left || self == .right ? .columns : .rows }
    /// Vrai quand on cherche un voisin situé avant la cellule sur l'axe.
    var isBackward: Bool { self == .left || self == .up }
}

/// Segment de séparateur déplaçable, exprimé en fractions de la surface.
///
/// Un séparateur n'est pas dessiné sur toute la longueur de la frontière : il ne matérialise que
/// les endroits où deux cellules se touchent réellement. Une cellule qui traverse la frontière ne
/// doit pas se voir barrée d'un trait.
struct GridDivider: Identifiable, Equatable, Sendable {
    /// Axe des pistes déplacées — `.columns` pour un séparateur vertical.
    var axis: GridAxis
    var boundary: Int
    /// Position de la frontière le long de `axis`, entre 0 et 1.
    var position: Double
    /// Début du segment sur l'axe perpendiculaire.
    var crossStart: Double
    /// Longueur du segment sur l'axe perpendiculaire.
    var crossExtent: Double
    /// Cellule dont l'arête engendre ce segment.
    var anchor: UUID

    var id: String { "\(axis.rawValue)-\(boundary)-\(anchor.uuidString)" }
}

extension GridEngine {
    /// Segments de séparateurs à afficher, un par arête de cellule tombant sur une frontière.
    static func dividers(in layout: GridLayout) -> [GridDivider] {
        var result: [GridDivider] = []
        for axis in GridAxis.allCases {
            let tracks = layout.tracks(on: axis)
            let cross: GridAxis = axis == .columns ? .rows : .columns
            let crossTracks = layout.tracks(on: cross)

            for cell in layout.cells {
                let boundary = cell.end(on: axis)
                guard boundary < tracks.count else { continue }
                result.append(GridDivider(
                    axis: axis,
                    boundary: boundary,
                    position: tracks[0..<boundary].reduce(0, +),
                    crossStart: crossTracks[0..<cell.start(on: cross)].reduce(0, +),
                    crossExtent: crossTracks[cell.start(on: cross)..<cell.end(on: cross)].reduce(0, +),
                    anchor: cell.id
                ))
            }
        }
        return result
    }

    /// Cellule voisine dans une direction, au sens du déplacement de focus.
    ///
    /// Quand plusieurs cellules touchent l'arête, on retient celle qui la recouvre le plus : c'est
    /// le comportement attendu quand on descend d'un pane large vers deux panes étroits.
    static func neighbour(in layout: GridLayout, of cellID: UUID, direction: GridDirection) -> UUID? {
        guard let cell = layout[cellID] else { return nil }
        let axis = direction.axis
        let cross: GridAxis = axis == .columns ? .rows : .columns
        let edge = direction.isBackward ? cell.start(on: axis) : cell.end(on: axis)

        let candidates = layout.cells.filter { candidate in
            candidate.id != cellID
                && (direction.isBackward ? candidate.end(on: axis) : candidate.start(on: axis)) == edge
        }

        return candidates.max { lhs, rhs in
            let a = overlap(lhs, cell, on: cross)
            let b = overlap(rhs, cell, on: cross)
            // Départage stable : à recouvrement égal, la cellule la plus haute (ou la plus à
            // gauche) gagne, pour que le déplacement du focus soit reproductible.
            return a != b ? a < b : lhs.start(on: cross) > rhs.start(on: cross)
        }?.id
    }

    private static func overlap(_ lhs: GridCell, _ rhs: GridCell, on axis: GridAxis) -> Int {
        max(0, min(lhs.end(on: axis), rhs.end(on: axis)) - max(lhs.start(on: axis), rhs.start(on: axis)))
    }
}
