#include "grid/GridEngine.hpp"
#include "grid/GridGeometry.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace termix;

namespace {

bool isApprox(double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; }

GridLayout quad() {
    GridLayout layout;
    layout.name = "2×2";
    layout.columns = {0.5, 0.5};
    layout.rows = {0.5, 0.5};
    layout.cells = {
        GridCell{Uuid::random(), 0, 0, 1, 1},
        GridCell{Uuid::random(), 1, 0, 1, 1},
        GridCell{Uuid::random(), 0, 1, 1, 1},
        GridCell{Uuid::random(), 1, 1, 1, 1},
    };
    return layout;
}

struct SplitLayout {
    GridLayout layout;
    Uuid left, topRight, bottomRight;
};

/// Colonne gauche pleine hauteur, deux cellules empilées à droite.
SplitLayout splitLayout() {
    auto layout = GridLayout::single();
    const auto left = layout.cells[0].id;
    const auto first = GridEngine::split(layout, left, GridAxis::Columns);
    REQUIRE(first.has_value());
    layout = first->layout;
    const auto second = GridEngine::split(layout, first->newCell, GridAxis::Rows);
    REQUIRE(second.has_value());
    return SplitLayout{second->layout, left, first->newCell, second->newCell};
}

}  // namespace

// MARK: - Séparateurs

TEST_CASE("Une grille d'une cellule n'a aucun séparateur", "[GridGeometry]") {
    REQUIRE(GridEngine::dividers(GridLayout::single()).empty());
}

TEST_CASE("Un séparateur par arête de cellule tombant sur une frontière", "[GridGeometry]") {
    const auto grid = splitLayout();
    const auto dividers = GridEngine::dividers(grid.layout);

    // Frontière verticale : deux segments, un par cellule de droite. Frontière horizontale : un
    // seul segment, celui de la cellule haut-droite. La colonne de gauche traverse la frontière
    // horizontale et ne doit donc pas être barrée.
    std::vector<GridDivider> vertical, horizontal;
    for (const auto& d : dividers) {
        (d.axis == GridAxis::Columns ? vertical : horizontal).push_back(d);
    }
    REQUIRE(vertical.size() == 1);
    REQUIRE(horizontal.size() == 1);
    for (const auto& d : vertical) REQUIRE(isApprox(d.position, 0.5));
    REQUIRE(horizontal.front().anchor == grid.topRight);
}

TEST_CASE("Le segment horizontal ne couvre que la moitié droite", "[GridGeometry]") {
    const auto grid = splitLayout();
    const auto dividers = GridEngine::dividers(grid.layout);
    const auto it = std::find_if(dividers.begin(), dividers.end(), [](const GridDivider& d) {
        return d.axis == GridAxis::Rows;
    });
    REQUIRE(it != dividers.end());
    REQUIRE(isApprox(it->crossStart, 0.5));
    REQUIRE(isApprox(it->crossExtent, 0.5));
}

TEST_CASE("Aucun séparateur sur le bord extérieur de la grille", "[GridGeometry]") {
    const auto dividers = GridEngine::dividers(quad());
    for (const auto& d : dividers) REQUIRE((d.position > 0 && d.position < 1));
    // 2×2 : deux segments verticaux (un par ligne) et deux horizontaux (un par colonne).
    const auto countAxis = [&](GridAxis axis) {
        return std::count_if(dividers.begin(), dividers.end(), [&](const GridDivider& d) { return d.axis == axis; });
    };
    REQUIRE(countAxis(GridAxis::Columns) == 2);
    REQUIRE(countAxis(GridAxis::Rows) == 2);
}

TEST_CASE("Chaque séparateur a un identifiant distinct", "[GridGeometry]") {
    const auto dividers = GridEngine::dividers(quad());
    std::set<std::string> ids;
    for (const auto& d : dividers) ids.insert(d.id());
    REQUIRE(ids.size() == dividers.size());
}

// MARK: - Navigation

TEST_CASE("Déplacement du focus vers un voisin direct", "[GridGeometry]") {
    const auto layout = quad();
    const auto topLeft = layout.cells[0].id;
    const auto topRight = layout.cells[1].id;
    const auto bottomLeft = layout.cells[2].id;

    REQUIRE(GridEngine::neighbour(layout, topLeft, GridDirection::Right) == topRight);
    REQUIRE(GridEngine::neighbour(layout, topLeft, GridDirection::Down) == bottomLeft);
    REQUIRE(GridEngine::neighbour(layout, topRight, GridDirection::Left) == topLeft);
    REQUIRE(GridEngine::neighbour(layout, bottomLeft, GridDirection::Up) == topLeft);
}

TEST_CASE("Pas de voisin au bord de la grille", "[GridGeometry]") {
    const auto layout = quad();
    const auto topLeft = layout.cells[0].id;
    REQUIRE_FALSE(GridEngine::neighbour(layout, topLeft, GridDirection::Left).has_value());
    REQUIRE_FALSE(GridEngine::neighbour(layout, topLeft, GridDirection::Up).has_value());
}

TEST_CASE("Face à deux voisins, celui qui recouvre le plus l'emporte", "[GridGeometry]") {
    // Colonne gauche pleine hauteur face à deux cellules empilées : partir de la gauche vers la
    // droite doit mener à la cellule du haut, qui commence à la même ligne.
    const auto grid = splitLayout();
    REQUIRE(GridEngine::neighbour(grid.layout, grid.left, GridDirection::Right) == grid.topRight);
    REQUIRE(GridEngine::neighbour(grid.layout, grid.topRight, GridDirection::Left) == grid.left);
    REQUIRE(GridEngine::neighbour(grid.layout, grid.bottomRight, GridDirection::Left) == grid.left);
    REQUIRE(GridEngine::neighbour(grid.layout, grid.topRight, GridDirection::Down) == grid.bottomRight);
}

TEST_CASE("Cellule inconnue : aucun voisin", "[GridGeometry]") {
    REQUIRE_FALSE(GridEngine::neighbour(quad(), Uuid::random(), GridDirection::Right).has_value());
}
