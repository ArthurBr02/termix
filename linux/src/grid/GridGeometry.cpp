#include "grid/GridGeometry.hpp"

#include <algorithm>
#include <numeric>

namespace termix {
namespace {

int overlap(const GridCell& lhs, const GridCell& rhs, GridAxis axis) {
    return std::max(0, std::min(lhs.end(axis), rhs.end(axis)) - std::max(lhs.start(axis), rhs.start(axis)));
}

}  // namespace

namespace GridEngine {

std::vector<GridDivider> dividers(const GridLayout& layout) {
    std::vector<GridDivider> result;
    for (const auto axis : kAllGridAxes) {
        const auto& tracks = layout.tracks(axis);
        const GridAxis cross = axis == GridAxis::Columns ? GridAxis::Rows : GridAxis::Columns;
        const auto& crossTracks = layout.tracks(cross);

        for (const auto& cell : layout.cells) {
            const int boundary = cell.end(axis);
            if (boundary >= static_cast<int>(tracks.size())) continue;

            result.push_back(GridDivider{
                axis,
                boundary,
                std::accumulate(tracks.begin(), tracks.begin() + boundary, 0.0),
                std::accumulate(crossTracks.begin(), crossTracks.begin() + cell.start(cross), 0.0),
                std::accumulate(
                    crossTracks.begin() + cell.start(cross), crossTracks.begin() + cell.end(cross), 0.0
                ),
                cell.id,
            });
        }
    }
    return result;
}

std::optional<Uuid> neighbour(const GridLayout& layout, const Uuid& cellID, GridDirection direction) {
    const auto* cellPtr = layout.find(cellID);
    if (!cellPtr) return std::nullopt;
    const GridCell& cell = *cellPtr;
    const GridAxis axis = axisOf(direction);
    const GridAxis cross = axis == GridAxis::Columns ? GridAxis::Rows : GridAxis::Columns;
    const bool backward = isBackward(direction);
    const int edge = backward ? cell.start(axis) : cell.end(axis);

    const GridCell* best = nullptr;
    for (const auto& candidate : layout.cells) {
        if (candidate.id == cellID) continue;
        const int candidateEdge = backward ? candidate.end(axis) : candidate.start(axis);
        if (candidateEdge != edge) continue;

        if (!best) {
            best = &candidate;
            continue;
        }
        const int a = overlap(*best, cell, cross);
        const int b = overlap(candidate, cell, cross);
        // Départage stable : à recouvrement égal, la cellule la plus haute (ou la plus à gauche)
        // gagne, pour que le déplacement du focus soit reproductible.
        const bool candidateWins = b != a ? b > a : candidate.start(cross) < best->start(cross);
        if (candidateWins) best = &candidate;
    }

    return best ? std::optional<Uuid>(best->id) : std::nullopt;
}

}  // namespace GridEngine
}  // namespace termix
