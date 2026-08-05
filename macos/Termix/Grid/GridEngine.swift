import Foundation

/// Résultat d'une demande de fermeture de cellule.
enum GridCloseOutcome: Equatable, Sendable {
    /// Un voisin a absorbé la cellule : elle a disparu de la grille. `absorbedBy` identifie le
    /// voisin, à qui revient naturellement le focus.
    case removed(layout: GridLayout, absorbedBy: UUID)
    /// Aucun voisin ne partage exactement l'arête opposée. La géométrie est conservée telle quelle ;
    /// c'est à l'appelant de vider la cellule et d'y afficher un lanceur.
    case vacated
}

/// Toutes les transformations de grille, sous forme de fonctions pures.
///
/// Aucune dépendance UI : c'est ce qui permet d'éprouver les invariants en tests unitaires plutôt
/// que de constater les recouvrements à l'écran.
enum GridEngine {
    /// Tolérance sur les sommes de fractions. Les scissions successives divisent des `Double` par
    /// deux, opération exacte en binaire ; la marge couvre les redimensionnements accumulés.
    static let epsilon = 1e-9

    // MARK: - Validation

    /// Vérifie les invariants. À appeler après chaque mutation dans les tests.
    static func validate(_ layout: GridLayout) throws(GridLayoutError) {
        try validateTracks(layout.columns, axis: .columns)
        try validateTracks(layout.rows, axis: .rows)

        guard !layout.cells.isEmpty else { throw .noCells }

        var seen = Set<UUID>()
        for cell in layout.cells {
            guard seen.insert(cell.id).inserted else { throw .duplicateCellID(cell.id) }
            guard cell.colSpan >= 1 else { throw .invalidSpan(cellID: cell.id, axis: .columns, span: cell.colSpan) }
            guard cell.rowSpan >= 1 else { throw .invalidSpan(cellID: cell.id, axis: .rows, span: cell.rowSpan) }
            guard cell.col >= 0, cell.colEnd <= layout.columns.count else {
                throw .cellOutOfBounds(cellID: cell.id, axis: .columns)
            }
            guard cell.row >= 0, cell.rowEnd <= layout.rows.count else {
                throw .cellOutOfBounds(cellID: cell.id, axis: .rows)
            }
        }

        // Couverture exacte : chaque emplacement de piste appartient à une et une seule cellule.
        var occupancy = [Bool](repeating: false, count: layout.columns.count * layout.rows.count)
        for cell in layout.cells {
            for row in cell.row..<cell.rowEnd {
                for col in cell.col..<cell.colEnd {
                    let index = row * layout.columns.count + col
                    guard !occupancy[index] else { throw .overlappingCells(col: col, row: row) }
                    occupancy[index] = true
                }
            }
        }
        if let flat = occupancy.firstIndex(of: false) {
            throw .uncoveredSlot(col: flat % layout.columns.count, row: flat / layout.columns.count)
        }

        // Forme canonique : une frontière où aucune cellule ne commence est invisible, donc
        // superflue. La laisser vivre ferait diverger deux dispositions visuellement identiques.
        for axis in GridAxis.allCases {
            for boundary in 1..<layout.tracks(on: axis).count
            where !layout.cells.contains(where: { $0.start(on: axis) == boundary }) {
                throw .redundantTrackBoundary(axis: axis, boundary: boundary)
            }
        }
    }

    private static func validateTracks(_ tracks: [Double], axis: GridAxis) throws(GridLayoutError) {
        guard !tracks.isEmpty else { throw .emptyTracks(axis: axis) }
        for (index, value) in tracks.enumerated() where !(value > 0) {
            throw .nonPositiveTrack(axis: axis, index: index, value: value)
        }
        let sum = tracks.reduce(0, +)
        guard abs(sum - 1) <= epsilon else { throw .tracksDoNotSumToOne(axis: axis, sum: sum) }
    }

    // MARK: - Scission

    /// Coupe une cellule en deux à parts égales sur l'axe demandé.
    ///
    /// Renvoie la nouvelle disposition et l'identifiant de la cellule créée, ou `nil` si la cellule
    /// n'appartient pas à la grille.
    static func split(
        _ layout: GridLayout,
        cell cellID: UUID,
        axis: GridAxis,
        newCellID: UUID = UUID()
    ) -> (layout: GridLayout, newCell: UUID)? {
        guard let target = layout[cellID] else { return nil }

        var result = layout
        // Frontière d'insertion : juste après la cellule coupée.
        let boundary = target.end(on: axis)
        let extent = layout.extent(of: target, on: axis)
        let half = extent / 2

        var tracks = layout.tracks(on: axis)
        for index in target.start(on: axis)..<boundary {
            tracks[index] /= 2
        }
        tracks.insert(half, at: boundary)

        result.cells = layout.cells.map { cell in
            var cell = cell
            // La cellule coupée garde ses pistes : elles viennent d'être réduites de moitié.
            guard cell.id != cellID else { return cell }

            if cell.start(on: axis) >= boundary {
                // Entièrement au-delà : elle se décale d'une piste, sa géométrie ne bouge pas.
                cell.shift(on: axis, by: 1)
            } else if cell.end(on: axis) >= boundary {
                // Elle traverse la frontière, ou s'y termine : dans les deux cas elle doit
                // reprendre la piste insérée, sans quoi celle-ci resterait à découvert sur ses
                // lignes. Sa largeur totale est inchangée (moitié réduite + moitié insérée).
                cell.grow(on: axis, by: 1)
            }
            return cell
        }

        var created = target
        created.id = newCellID
        created.setStart(on: axis, to: boundary)
        created.setSpan(on: axis, to: 1)
        result.cells.append(created)

        result.setTracks(normalized(tracks), on: axis)
        return (result, newCellID)
    }

    // MARK: - Fermeture

    /// Ferme une cellule en la faisant absorber par un voisin partageant exactement l'arête opposée.
    ///
    /// Ordre de préférence : gauche, droite, haut, bas — le même quel que soit l'historique, pour
    /// que fermer puis rouvrir donne un résultat prévisible.
    static func close(_ layout: GridLayout, cell cellID: UUID) -> GridCloseOutcome {
        guard let target = layout[cellID], layout.cells.count > 1 else { return .vacated }

        let candidates: [(GridAxis, Bool)] = [(.columns, true), (.columns, false), (.rows, true), (.rows, false)]
        for (axis, before) in candidates {
            guard let neighbour = neighbour(of: target, in: layout, axis: axis, before: before) else { continue }

            var result = layout
            result.cells.removeAll { $0.id == cellID }
            guard let index = result.cells.firstIndex(where: { $0.id == neighbour.id }) else { continue }
            if before {
                result.cells[index].grow(on: axis, by: target.span(on: axis))
            } else {
                result.cells[index].setStart(on: axis, to: target.start(on: axis))
                result.cells[index].grow(on: axis, by: target.span(on: axis))
            }
            return .removed(layout: canonicalized(result), absorbedBy: neighbour.id)
        }

        return .vacated
    }

    /// Voisin collé à `cell` sur `axis`, couvrant exactement la même tranche sur l'autre axe.
    ///
    /// L'égalité stricte est voulue : un voisin qui déborde ne peut pas s'étendre sans laisser un
    /// trou ou créer un recouvrement.
    private static func neighbour(
        of cell: GridCell,
        in layout: GridLayout,
        axis: GridAxis,
        before: Bool
    ) -> GridCell? {
        let other: GridAxis = axis == .columns ? .rows : .columns
        return layout.cells.first { candidate in
            candidate.id != cell.id
                && candidate.start(on: other) == cell.start(on: other)
                && candidate.span(on: other) == cell.span(on: other)
                && (before
                    ? candidate.end(on: axis) == cell.start(on: axis)
                    : candidate.start(on: axis) == cell.end(on: axis))
        }
    }

    // MARK: - Redimensionnement

    /// Déplace la frontière entre les pistes `boundary - 1` et `boundary`.
    ///
    /// `delta` est une fraction de la surface totale, positive vers la droite (ou vers le bas). Le
    /// déplacement est écrêté pour qu'aucune cellule ne passe sous `minimumExtent` : la contrainte
    /// s'exprime en fraction, à charge de l'appelant de la dériver de la taille d'une cellule de
    /// caractère (≈ 20 colonnes, 4 lignes) et de la taille du conteneur.
    static func resize(
        _ layout: GridLayout,
        axis: GridAxis,
        boundary: Int,
        delta: Double,
        minimumExtent: Double
    ) -> GridLayout {
        var tracks = layout.tracks(on: axis)
        guard boundary >= 1, boundary < tracks.count else { return layout }

        let floor = max(minimumExtent, epsilon)
        // Une cellule qui s'arrête à la frontière gagne `delta`, une qui y commence le perd ;
        // celles qui traversent gardent leur taille et n'entrent donc pas dans le calcul.
        var upperBound = Double.greatestFiniteMagnitude
        var lowerBound = -Double.greatestFiniteMagnitude
        for cell in layout.cells {
            let extent = layout.extent(of: cell, on: axis)
            if cell.start(on: axis) == boundary {
                upperBound = min(upperBound, extent - floor)
            } else if cell.end(on: axis) == boundary {
                lowerBound = max(lowerBound, floor - extent)
            }
        }
        // Les bornes par cellule ne suffisent pas : une piste partagée par une cellule qui la
        // déborde peut passer sous zéro bien avant que la cellule n'atteigne sa taille minimale.
        upperBound = min(upperBound, tracks[boundary] - epsilon)
        lowerBound = max(lowerBound, epsilon - tracks[boundary - 1])

        // Ramener zéro dans l'intervalle : quand une cellule est déjà sous la taille minimale, on
        // interdit de la rétrécir davantage sans pour autant corriger d'office sa taille.
        let clamped = min(max(delta, min(0, lowerBound)), max(0, upperBound))
        guard clamped.isFinite, clamped != 0 else { return layout }

        tracks[boundary - 1] += clamped
        tracks[boundary] -= clamped

        var result = layout
        result.setTracks(normalized(tracks), on: axis)
        return result
    }

    // MARK: - Forme canonique

    /// Fusionne les pistes que plus aucune cellule ne délimite.
    ///
    /// Après une fermeture, une frontière peut ne plus servir à personne : deux pistes contiguës
    /// n'y sont alors séparées que sur le papier. On les recolle pour que deux grilles d'apparence
    /// identique aient la même représentation.
    static func canonicalized(_ layout: GridLayout) -> GridLayout {
        var result = layout
        for axis in GridAxis.allCases {
            var tracks = result.tracks(on: axis)
            // De droite à gauche : fusionner décale les indices supérieurs.
            for boundary in stride(from: tracks.count - 1, through: 1, by: -1)
            where !result.cells.contains(where: { $0.start(on: axis) == boundary }) {
                tracks[boundary - 1] += tracks[boundary]
                tracks.remove(at: boundary)
                result.cells = result.cells.map { cell in
                    var cell = cell
                    if cell.start(on: axis) > boundary {
                        cell.shift(on: axis, by: -1)
                    } else if cell.end(on: axis) > boundary {
                        // Aucune cellule ne commence à `boundary` : celles qui couvrent cette
                        // piste la traversent forcément, et perdent donc une piste sans changer
                        // de taille.
                        cell.grow(on: axis, by: -1)
                    }
                    return cell
                }
            }
            result.setTracks(normalized(tracks), on: axis)
        }
        return result
    }

    /// Ramène la somme à 1 exactement, pour que la dérive flottante ne s'accumule pas d'une
    /// opération à l'autre.
    private static func normalized(_ tracks: [Double]) -> [Double] {
        let sum = tracks.reduce(0, +)
        guard sum > 0 else { return tracks }
        return tracks.map { $0 / sum }
    }
}

// MARK: - Manipulation par axe

private extension GridCell {
    mutating func shift(on axis: GridAxis, by amount: Int) {
        switch axis {
        case .columns: col += amount
        case .rows: row += amount
        }
    }

    mutating func grow(on axis: GridAxis, by amount: Int) {
        switch axis {
        case .columns: colSpan += amount
        case .rows: rowSpan += amount
        }
    }

    mutating func setStart(on axis: GridAxis, to value: Int) {
        switch axis {
        case .columns: col = value
        case .rows: row = value
        }
    }

    mutating func setSpan(on axis: GridAxis, to value: Int) {
        switch axis {
        case .columns: colSpan = value
        case .rows: rowSpan = value
        }
    }
}

private extension GridLayout {
    mutating func setTracks(_ tracks: [Double], on axis: GridAxis) {
        switch axis {
        case .columns: columns = tracks
        case .rows: rows = tracks
        }
    }
}
