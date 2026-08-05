#pragma once

#include "grid/GridLayout.hpp"
#include "support/Uuid.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Direction de déplacement du focus entre panes.
enum class GridDirection { Left, Right, Up, Down };

inline constexpr std::array<GridDirection, 4> kAllGridDirections{
    GridDirection::Left, GridDirection::Right, GridDirection::Up, GridDirection::Down,
};

[[nodiscard]] inline GridAxis axisOf(GridDirection direction) {
    return (direction == GridDirection::Left || direction == GridDirection::Right) ? GridAxis::Columns
                                                                                    : GridAxis::Rows;
}

/// Vrai quand on cherche un voisin situé avant la cellule sur l'axe.
[[nodiscard]] inline bool isBackward(GridDirection direction) {
    return direction == GridDirection::Left || direction == GridDirection::Up;
}

/// Segment de séparateur déplaçable, exprimé en fractions de la surface.
///
/// Un séparateur n'est pas dessiné sur toute la longueur de la frontière : il ne matérialise que
/// les endroits où deux cellules se touchent réellement. Une cellule qui traverse la frontière ne
/// doit pas se voir barrée d'un trait.
struct GridDivider {
    /// Axe des pistes déplacées — `Columns` pour un séparateur vertical.
    GridAxis axis;
    int boundary;
    /// Position de la frontière le long de `axis`, entre 0 et 1.
    double position;
    /// Début du segment sur l'axe perpendiculaire.
    double crossStart;
    /// Longueur du segment sur l'axe perpendiculaire.
    double crossExtent;
    /// Cellule dont l'arête engendre ce segment.
    Uuid anchor;

    [[nodiscard]] std::string id() const {
        return toString(axis) + "-" + std::to_string(boundary) + "-" + anchor.string();
    }

    friend bool operator==(const GridDivider&, const GridDivider&) = default;
};

namespace GridEngine {

/// Segments de séparateurs à afficher, un par arête de cellule tombant sur une frontière.
[[nodiscard]] std::vector<GridDivider> dividers(const GridLayout& layout);

/// Cellule voisine dans une direction, au sens du déplacement de focus.
///
/// Quand plusieurs cellules touchent l'arête, on retient celle qui la recouvre le plus : c'est le
/// comportement attendu quand on descend d'un pane large vers deux panes étroits.
[[nodiscard]] std::optional<Uuid> neighbour(const GridLayout& layout, const Uuid& cellID, GridDirection direction);

}  // namespace GridEngine

}  // namespace termix
