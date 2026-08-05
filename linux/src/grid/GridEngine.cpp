#include "grid/GridEngine.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>

namespace termix {
namespace GridEngine {
namespace {

Result<void, GridLayoutError> validateTracks(const std::vector<double>& tracks, GridAxis axis) {
    if (tracks.empty()) return fail(GridLayoutError::emptyTracks(axis));
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (!(tracks[i] > 0)) {
            return fail(GridLayoutError::nonPositiveTrack(axis, static_cast<int>(i), tracks[i]));
        }
    }
    const double sum = std::accumulate(tracks.begin(), tracks.end(), 0.0);
    if (std::abs(sum - 1) > epsilon) return fail(GridLayoutError::tracksDoNotSumToOne(axis, sum));
    return Result<void, GridLayoutError>::success();
}

/// Ramène la somme à 1 exactement, pour que la dérive flottante ne s'accumule pas d'une opération
/// à l'autre.
std::vector<double> normalized(std::vector<double> tracks) {
    const double sum = std::accumulate(tracks.begin(), tracks.end(), 0.0);
    if (!(sum > 0)) return tracks;
    for (auto& value : tracks) value /= sum;
    return tracks;
}

/// Voisin collé à `cell` sur `axis`, couvrant exactement la même tranche sur l'autre axe.
///
/// L'égalité stricte est voulue : un voisin qui déborde ne peut pas s'étendre sans laisser un trou
/// ou créer un recouvrement.
const GridCell* neighbourForClose(const GridCell& cell, const GridLayout& layout, GridAxis axis, bool before) {
    const GridAxis other = axis == GridAxis::Columns ? GridAxis::Rows : GridAxis::Columns;
    for (const auto& candidate : layout.cells) {
        if (candidate.id == cell.id) continue;
        if (candidate.start(other) != cell.start(other) || candidate.span(other) != cell.span(other)) continue;
        const bool edgeMatches = before ? candidate.end(axis) == cell.start(axis)
                                        : candidate.start(axis) == cell.end(axis);
        if (edgeMatches) return &candidate;
    }
    return nullptr;
}

}  // namespace

Result<void, GridLayoutError> validate(const GridLayout& layout) {
    auto columnsCheck = validateTracks(layout.columns, GridAxis::Columns);
    if (!columnsCheck.ok()) return columnsCheck;
    auto rowsCheck = validateTracks(layout.rows, GridAxis::Rows);
    if (!rowsCheck.ok()) return rowsCheck;

    if (layout.cells.empty()) return fail(GridLayoutError::noCells());

    std::set<Uuid> seen;
    for (const auto& cell : layout.cells) {
        if (!seen.insert(cell.id).second) return fail(GridLayoutError::duplicateCellID(cell.id));
        if (cell.colSpan < 1) return fail(GridLayoutError::invalidSpan(cell.id, GridAxis::Columns, cell.colSpan));
        if (cell.rowSpan < 1) return fail(GridLayoutError::invalidSpan(cell.id, GridAxis::Rows, cell.rowSpan));
        if (cell.col < 0 || cell.colEnd() > static_cast<int>(layout.columns.size())) {
            return fail(GridLayoutError::cellOutOfBounds(cell.id, GridAxis::Columns));
        }
        if (cell.row < 0 || cell.rowEnd() > static_cast<int>(layout.rows.size())) {
            return fail(GridLayoutError::cellOutOfBounds(cell.id, GridAxis::Rows));
        }
    }

    // Couverture exacte : chaque emplacement de piste appartient à une et une seule cellule.
    std::vector<bool> occupancy(layout.columns.size() * layout.rows.size(), false);
    for (const auto& cell : layout.cells) {
        for (int row = cell.row; row < cell.rowEnd(); ++row) {
            for (int col = cell.col; col < cell.colEnd(); ++col) {
                const auto index = static_cast<std::size_t>(row) * layout.columns.size() + static_cast<std::size_t>(col);
                if (occupancy[index]) return fail(GridLayoutError::overlappingCells(col, row));
                occupancy[index] = true;
            }
        }
    }
    const auto flat = std::find(occupancy.begin(), occupancy.end(), false);
    if (flat != occupancy.end()) {
        const auto index = static_cast<std::size_t>(std::distance(occupancy.begin(), flat));
        return fail(GridLayoutError::uncoveredSlot(
            static_cast<int>(index % layout.columns.size()), static_cast<int>(index / layout.columns.size())
        ));
    }

    // Forme canonique : une frontière où aucune cellule ne commence est invisible, donc superflue.
    // La laisser vivre ferait diverger deux dispositions visuellement identiques.
    for (const auto axis : kAllGridAxes) {
        const auto trackCount = layout.tracks(axis).size();
        for (std::size_t boundary = 1; boundary < trackCount; ++boundary) {
            const bool used = std::any_of(layout.cells.begin(), layout.cells.end(), [&](const GridCell& cell) {
                return cell.start(axis) == static_cast<int>(boundary);
            });
            if (!used) return fail(GridLayoutError::redundantTrackBoundary(axis, static_cast<int>(boundary)));
        }
    }

    return Result<void, GridLayoutError>::success();
}

std::optional<SplitResult> split(const GridLayout& layout, const Uuid& cellID, GridAxis axis, Uuid newCellID) {
    const auto* targetPtr = layout.find(cellID);
    if (!targetPtr) return std::nullopt;
    const GridCell target = *targetPtr;

    GridLayout result = layout;
    // Frontière d'insertion : juste après la cellule coupée.
    const int boundary = target.end(axis);
    const double extent = layout.extent(target, axis);
    const double half = extent / 2;

    std::vector<double> tracks = layout.tracks(axis);
    for (int index = target.start(axis); index < boundary; ++index) tracks[static_cast<std::size_t>(index)] /= 2;
    tracks.insert(tracks.begin() + boundary, half);

    std::vector<GridCell> cells;
    cells.reserve(layout.cells.size() + 1);
    for (auto cell : layout.cells) {
        // La cellule coupée garde ses pistes : elles viennent d'être réduites de moitié.
        if (cell.id != cellID) {
            if (cell.start(axis) >= boundary) {
                // Entièrement au-delà : elle se décale d'une piste, sa géométrie ne bouge pas.
                cell.shift(axis, 1);
            } else if (cell.end(axis) >= boundary) {
                // Elle traverse la frontière, ou s'y termine : dans les deux cas elle doit
                // reprendre la piste insérée, sans quoi celle-ci resterait à découvert sur ses
                // lignes. Sa largeur totale est inchangée (moitié réduite + moitié insérée).
                cell.grow(axis, 1);
            }
        }
        cells.push_back(cell);
    }

    GridCell created = target;
    created.id = newCellID;
    created.setStart(axis, boundary);
    created.setSpan(axis, 1);
    cells.push_back(created);

    result.cells = std::move(cells);
    result.setTracks(normalized(tracks), axis);
    return SplitResult{result, newCellID};
}

GridCloseOutcome::Outcome close(const GridLayout& layout, const Uuid& cellID) {
    const auto* targetPtr = layout.find(cellID);
    if (!targetPtr || layout.cells.size() <= 1) return GridCloseOutcome::Vacated{};
    const GridCell target = *targetPtr;

    const std::vector<std::pair<GridAxis, bool>> candidates{
        {GridAxis::Columns, true}, {GridAxis::Columns, false}, {GridAxis::Rows, true}, {GridAxis::Rows, false},
    };

    for (const auto& [axis, before] : candidates) {
        const auto* neighbour = neighbourForClose(target, layout, axis, before);
        if (!neighbour) continue;
        const Uuid neighbourID = neighbour->id;

        GridLayout result = layout;
        result.cells.erase(
            std::remove_if(result.cells.begin(), result.cells.end(), [&](const GridCell& c) { return c.id == cellID; }),
            result.cells.end()
        );
        const auto it = std::find_if(result.cells.begin(), result.cells.end(), [&](const GridCell& c) {
            return c.id == neighbourID;
        });
        if (it == result.cells.end()) continue;

        if (before) {
            it->grow(axis, target.span(axis));
        } else {
            it->setStart(axis, target.start(axis));
            it->grow(axis, target.span(axis));
        }
        return GridCloseOutcome::Removed{canonicalized(result), neighbourID};
    }

    return GridCloseOutcome::Vacated{};
}

GridLayout resize(const GridLayout& layout, GridAxis axis, int boundary, double delta, double minimumExtent) {
    std::vector<double> tracks = layout.tracks(axis);
    if (boundary < 1 || boundary >= static_cast<int>(tracks.size())) return layout;

    const double floor = std::max(minimumExtent, epsilon);
    // Une cellule qui s'arrête à la frontière gagne `delta`, une qui y commence le perd ; celles
    // qui traversent gardent leur taille et n'entrent donc pas dans le calcul.
    double upperBound = std::numeric_limits<double>::max();
    double lowerBound = -std::numeric_limits<double>::max();
    for (const auto& cell : layout.cells) {
        const double extent = layout.extent(cell, axis);
        if (cell.start(axis) == boundary) {
            upperBound = std::min(upperBound, extent - floor);
        } else if (cell.end(axis) == boundary) {
            lowerBound = std::max(lowerBound, floor - extent);
        }
    }
    // Les bornes par cellule ne suffisent pas : une piste partagée par une cellule qui la déborde
    // peut passer sous zéro bien avant que la cellule n'atteigne sa taille minimale.
    upperBound = std::min(upperBound, tracks[static_cast<std::size_t>(boundary)] - epsilon);
    lowerBound = std::max(lowerBound, epsilon - tracks[static_cast<std::size_t>(boundary - 1)]);

    // Ramener zéro dans l'intervalle : quand une cellule est déjà sous la taille minimale, on
    // interdit de la rétrécir davantage sans pour autant corriger d'office sa taille.
    const double clamped = std::min(std::max(delta, std::min(0.0, lowerBound)), std::max(0.0, upperBound));
    if (!std::isfinite(clamped) || clamped == 0) return layout;

    tracks[static_cast<std::size_t>(boundary - 1)] += clamped;
    tracks[static_cast<std::size_t>(boundary)] -= clamped;

    GridLayout result = layout;
    result.setTracks(normalized(tracks), axis);
    return result;
}

GridLayout canonicalized(const GridLayout& layout) {
    GridLayout result = layout;
    for (const auto axis : kAllGridAxes) {
        std::vector<double> tracks = result.tracks(axis);
        // De droite à gauche : fusionner décale les indices supérieurs.
        for (int boundary = static_cast<int>(tracks.size()) - 1; boundary >= 1; --boundary) {
            const bool used = std::any_of(result.cells.begin(), result.cells.end(), [&](const GridCell& cell) {
                return cell.start(axis) == boundary;
            });
            if (used) continue;

            tracks[static_cast<std::size_t>(boundary - 1)] += tracks[static_cast<std::size_t>(boundary)];
            tracks.erase(tracks.begin() + boundary);
            for (auto& cell : result.cells) {
                if (cell.start(axis) > boundary) {
                    cell.shift(axis, -1);
                } else if (cell.end(axis) > boundary) {
                    // Aucune cellule ne commence à `boundary` : celles qui couvrent cette piste la
                    // traversent forcément, et perdent donc une piste sans changer de taille.
                    cell.grow(axis, -1);
                }
            }
        }
        result.setTracks(normalized(tracks), axis);
    }
    return result;
}

}  // namespace GridEngine
}  // namespace termix
