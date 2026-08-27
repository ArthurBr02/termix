#include "grid/GridEngine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <cstdio>
#include <map>
#include <string>

using namespace termix;

namespace {

bool isApprox(double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; }

/// Grille 2×2 canonique, cellules dans l'ordre (0,0), (1,0), (0,1), (1,1).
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

struct Frame {
    double x, y, width, height;

    [[nodiscard]] bool approx(const Frame& other, double tolerance = 1e-9) const {
        return isApprox(x, other.x, tolerance) && isApprox(y, other.y, tolerance) &&
               isApprox(width, other.width, tolerance) && isApprox(height, other.height, tolerance);
    }

    [[nodiscard]] std::string description() const {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "(%.4f, %.4f, %.4f × %.4f)", x, y, width, height);
        return buffer;
    }
};

std::map<Uuid, Frame> frames(const GridLayout& layout) {
    std::map<Uuid, Frame> result;
    for (const auto& cell : layout.cells) {
        const auto frame = layout.fractionalFrame(cell);
        result.emplace(cell.id, Frame{frame.x, frame.y, frame.width, frame.height});
    }
    return result;
}

/// Générateur déterministe : un test de propriété qui échoue doit pouvoir être rejoué à l'identique.
struct SplitMix64 {
    std::uint64_t state;

    explicit SplitMix64(std::uint64_t seed) : state(seed) {}

    std::uint64_t next() {
        state += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    std::uint64_t next(std::uint64_t upperBound) { return upperBound == 0 ? 0 : next() % upperBound; }
};

}  // namespace

// MARK: - Validation

TEST_CASE("Une grille d'une cellule est valide", "[GridEngine]") {
    REQUIRE(GridEngine::validate(GridLayout::single()).ok());
}

TEST_CASE("Une grille 2×2 canonique est valide", "[GridEngine]") {
    REQUIRE(GridEngine::validate(quad()).ok());
}

TEST_CASE("Recouvrement détecté", "[GridEngine]") {
    auto layout = quad();
    layout.cells[1].col = 0;
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::overlappingCells(0, 0));
}

TEST_CASE("Emplacement non couvert détecté", "[GridEngine]") {
    auto layout = quad();
    layout.cells.pop_back();
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::uncoveredSlot(1, 1));
}

TEST_CASE("Fractions ne sommant pas à 1", "[GridEngine]") {
    auto layout = quad();
    layout.columns = {0.5, 0.4};
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::tracksDoNotSumToOne(GridAxis::Columns, 0.9));
}

TEST_CASE("Piste de fraction nulle", "[GridEngine]") {
    auto layout = quad();
    layout.columns = {1, 0};
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::nonPositiveTrack(GridAxis::Columns, 1, 0));
}

TEST_CASE("Cellule hors bornes", "[GridEngine]") {
    auto layout = GridLayout::single();
    layout.cells[0].colSpan = 2;
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::cellOutOfBounds(layout.cells[0].id, GridAxis::Columns));
}

TEST_CASE("Identifiant en double", "[GridEngine]") {
    auto layout = quad();
    layout.cells[1].id = layout.cells[0].id;
    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::duplicateCellID(layout.cells[0].id));
}

TEST_CASE("Frontière que personne n'utilise", "[GridEngine]") {
    // Deux colonnes, mais une seule cellule les traversant : la frontière est invisible.
    GridLayout layout;
    layout.name = "redondante";
    layout.columns = {0.5, 0.5};
    layout.rows = {1};
    layout.cells = {GridCell{Uuid::random(), 0, 0, 2, 1}};

    const auto result = GridEngine::validate(layout);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == GridLayoutError::redundantTrackBoundary(GridAxis::Columns, 1));
}

// MARK: - Scission

TEST_CASE("Scinder en colonnes coupe la cellule en deux moitiés", "[GridEngine]") {
    const auto axis = GENERATE(GridAxis::Columns, GridAxis::Rows);
    const auto layout = GridLayout::single();
    const auto source = layout.cells[0].id;
    const auto result = GridEngine::split(layout, source, axis);
    REQUIRE(result.has_value());

    REQUIRE(GridEngine::validate(result->layout).ok());
    REQUIRE(result->layout.cells.size() == 2);
    REQUIRE(result->layout.tracks(axis) == std::vector<double>{0.5, 0.5});

    const auto* original = result->layout.find(source);
    const auto* created = result->layout.find(result->newCell);
    REQUIRE(original != nullptr);
    REQUIRE(created != nullptr);
    REQUIRE(isApprox(result->layout.extent(*original, axis), 0.5));
    REQUIRE(isApprox(result->layout.extent(*created, axis), 0.5));
}

TEST_CASE("La nouvelle cellule apparaît après l'ancienne", "[GridEngine]") {
    const auto layout = GridLayout::single();
    const auto result = GridEngine::split(layout, layout.cells[0].id, GridAxis::Columns);
    REQUIRE(result.has_value());
    const auto* created = result->layout.find(result->newCell);
    REQUIRE(created != nullptr);
    REQUIRE(created->col == 1);
}

TEST_CASE("Scinder une cellule d'une grille 2×2 ne déplace aucune autre cellule", "[GridEngine]") {
    // Cas que l'algorithme du plan initial ratait : la cellule qui se termine sur la frontière
    // d'insertion mais vit sur d'autres lignes doit reprendre la piste insérée, sinon elle
    // rétrécit et laisse un trou.
    const auto layout = quad();
    const auto target = layout.cells[0].id;
    const auto before = frames(layout);

    const auto result = GridEngine::split(layout, target, GridAxis::Columns);
    REQUIRE(result.has_value());
    REQUIRE(GridEngine::validate(result->layout).ok());

    const auto after = frames(result->layout);
    for (const auto& [id, frame] : before) {
        if (id == target) continue;
        const auto it = after.find(id);
        REQUIRE(it != after.end());
        INFO("la cellule " << id.string() << " a bougé : " << frame.description() << " -> " << it->second.description());
        REQUIRE(it->second.approx(frame));
    }
}

TEST_CASE("Scission enchaînée : colonne de gauche pleine hauteur", "[GridEngine]") {
    // Scénario de recette J1 : une cellule, scission verticale, puis scission horizontale de la
    // moitié droite. La gauche doit couvrir les deux lignes.
    auto layout = GridLayout::single();
    const auto left = layout.cells[0].id;

    const auto first = GridEngine::split(layout, left, GridAxis::Columns);
    REQUIRE(first.has_value());
    layout = first->layout;
    const auto second = GridEngine::split(layout, first->newCell, GridAxis::Rows);
    REQUIRE(second.has_value());
    layout = second->layout;
    REQUIRE(GridEngine::validate(layout).ok());

    const auto* leftCell = layout.find(left);
    REQUIRE(leftCell != nullptr);
    REQUIRE(leftCell->rowSpan == 2);
    REQUIRE(isApprox(layout.height(*leftCell), 1));
    REQUIRE(isApprox(layout.width(*leftCell), 0.5));
    REQUIRE(layout.cells.size() == 3);
}

TEST_CASE("Scinder une cellule inconnue ne fait rien", "[GridEngine]") {
    REQUIRE_FALSE(GridEngine::split(GridLayout::single(), Uuid::random(), GridAxis::Columns).has_value());
}

// MARK: - Fermeture

TEST_CASE("Le voisin de gauche est prioritaire", "[GridEngine]") {
    auto layout = GridLayout::single();
    const auto left = layout.cells[0].id;
    const auto split = GridEngine::split(layout, left, GridAxis::Columns);
    REQUIRE(split.has_value());
    layout = split->layout;

    const auto outcome = GridEngine::close(layout, split->newCell);
    const auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome);
    REQUIRE(removed != nullptr);
    REQUIRE(GridEngine::validate(removed->layout).ok());
    REQUIRE(removed->layout.cells.size() == 1);
    REQUIRE(removed->layout.cells[0].id == left);
    REQUIRE(removed->layout.columns == std::vector<double>{1});
}

TEST_CASE("À défaut de voisin à gauche, celui de droite absorbe", "[GridEngine]") {
    auto layout = GridLayout::single();
    const auto left = layout.cells[0].id;
    const auto split = GridEngine::split(layout, left, GridAxis::Columns);
    REQUIRE(split.has_value());
    layout = split->layout;

    const auto outcome = GridEngine::close(layout, left);
    const auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome);
    REQUIRE(removed != nullptr);
    REQUIRE(GridEngine::validate(removed->layout).ok());
    REQUIRE(removed->layout.cells.size() == 1);
    REQUIRE(removed->layout.cells[0].id == split->newCell);
    REQUIRE(removed->layout.cells[0].col == 0);
}

TEST_CASE("Fermer laisse la place vacante quand aucun voisin ne colle exactement", "[GridEngine]") {
    // Colonne gauche pleine hauteur, deux cellules à droite : fermer la droite haute n'a pas de
    // voisin partageant exactement son arête.
    auto layout = GridLayout::single();
    const auto first = GridEngine::split(layout, layout.cells[0].id, GridAxis::Columns);
    REQUIRE(first.has_value());
    layout = first->layout;
    const auto second = GridEngine::split(layout, first->newCell, GridAxis::Rows);
    REQUIRE(second.has_value());
    layout = second->layout;

    // La cellule haut-droite a pour voisins : à gauche une cellule deux fois plus haute, en bas
    // une cellule de même largeur — donc absorbable par le bas, pas par la gauche.
    const auto outcome = GridEngine::close(layout, first->newCell);
    const auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome);
    REQUIRE(removed != nullptr);
    REQUIRE(GridEngine::validate(removed->layout).ok());
    REQUIRE(removed->layout.cells.size() == 2);
    REQUIRE(removed->layout.rows == std::vector<double>{1});
}

TEST_CASE("Fermer la dernière cellule est refusé", "[GridEngine]") {
    const auto layout = GridLayout::single();
    const auto outcome = GridEngine::close(layout, layout.cells[0].id);
    REQUIRE(std::holds_alternative<GridCloseOutcome::Vacated>(outcome));
}

TEST_CASE("Fermer une cellule inconnue ne fait rien", "[GridEngine]") {
    const auto outcome = GridEngine::close(quad(), Uuid::random());
    REQUIRE(std::holds_alternative<GridCloseOutcome::Vacated>(outcome));
}

TEST_CASE("Une pile de trois cellules se referme sans trou, dans n'importe quel ordre", "[GridEngine]") {
    for (int victim = 0; victim < 3; ++victim) {
        auto layout = GridLayout::single();
        const auto a = layout.cells[0].id;
        const auto firstSplit = GridEngine::split(layout, a, GridAxis::Rows);
        REQUIRE(firstSplit.has_value());
        layout = firstSplit->layout;
        const auto secondSplit = GridEngine::split(layout, firstSplit->newCell, GridAxis::Rows);
        REQUIRE(secondSplit.has_value());
        layout = secondSplit->layout;
        REQUIRE(GridEngine::validate(layout).ok());

        const std::array<Uuid, 3> ids{a, firstSplit->newCell, secondSplit->newCell};
        const auto outcome = GridEngine::close(layout, ids[static_cast<std::size_t>(victim)]);
        const auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome);
        REQUIRE(removed != nullptr);
        REQUIRE(GridEngine::validate(removed->layout).ok());
        REQUIRE(removed->layout.cells.size() == 2);
        REQUIRE(removed->layout.rows.size() == 2);
    }
}

// MARK: - Redimensionnement

TEST_CASE("Déplacer un séparateur transfère la fraction d'une piste à l'autre", "[GridEngine]") {
    const auto layout = quad();
    const auto result = GridEngine::resize(layout, GridAxis::Columns, 1, 0.2, 0.05);
    REQUIRE(GridEngine::validate(result).ok());
    REQUIRE(isApprox(result.columns[0], 0.7));
    REQUIRE(isApprox(result.columns[1], 0.3));
    REQUIRE(result.rows == layout.rows);
}

TEST_CASE("Le déplacement est écrêté par la taille minimale", "[GridEngine]") {
    const auto layout = quad();
    const auto result = GridEngine::resize(layout, GridAxis::Columns, 1, 10, 0.2);
    REQUIRE(GridEngine::validate(result).ok());
    REQUIRE(isApprox(result.columns[1], 0.2));
    REQUIRE(isApprox(result.columns[0], 0.8));
}

TEST_CASE("L'écrêtage joue aussi dans le sens négatif", "[GridEngine]") {
    const auto layout = quad();
    const auto result = GridEngine::resize(layout, GridAxis::Columns, 1, -10, 0.3);
    REQUIRE(GridEngine::validate(result).ok());
    REQUIRE(isApprox(result.columns[0], 0.3));
    REQUIRE(isApprox(result.columns[1], 0.7));
}

TEST_CASE("Une cellule qui traverse la frontière n'impose pas de contrainte", "[GridEngine]") {
    // La cellule du haut couvre les deux colonnes : elle garde sa taille quoi qu'il arrive.
    GridLayout layout;
    layout.name = "T";
    layout.columns = {0.5, 0.5};
    layout.rows = {0.5, 0.5};
    layout.cells = {
        GridCell{Uuid::random(), 0, 0, 2, 1},
        GridCell{Uuid::random(), 0, 1, 1, 1},
        GridCell{Uuid::random(), 1, 1, 1, 1},
    };
    REQUIRE(GridEngine::validate(layout).ok());
    const auto result = GridEngine::resize(layout, GridAxis::Columns, 1, 0.25, 0.1);
    REQUIRE(GridEngine::validate(result).ok());
    REQUIRE(isApprox(result.columns[0], 0.75));
}

TEST_CASE("Frontière hors bornes : aucun effet", "[GridEngine]") {
    const auto boundary = GENERATE(0, 1, 2, -1);
    const auto layout = GridLayout::single();
    REQUIRE(GridEngine::resize(layout, GridAxis::Columns, boundary, 0.1, 0) == layout);
}

// MARK: - Forme canonique

TEST_CASE("Les pistes que plus personne ne délimite fusionnent", "[GridEngine]") {
    GridLayout layout;
    layout.name = "redondante";
    layout.columns = {0.25, 0.25, 0.5};
    layout.rows = {1};
    layout.cells = {GridCell{Uuid::random(), 0, 0, 2, 1}, GridCell{Uuid::random(), 2, 0, 1, 1}};

    const auto result = GridEngine::canonicalized(layout);
    REQUIRE(GridEngine::validate(result).ok());
    REQUIRE(result.columns.size() == 2);
    REQUIRE(isApprox(result.columns[0], 0.5));
    REQUIRE(result.cells[0].colSpan == 1);
    REQUIRE(result.cells[1].col == 1);
}

// MARK: - Propriétés sur séquences aléatoires

TEST_CASE("Mille opérations aléatoires conservent tous les invariants", "[GridEngine]") {
    SplitMix64 random(0x5EED1234ABCD0001ULL);

    for (int run = 0; run < 40; ++run) {
        auto layout = GridLayout::single("aléatoire " + std::to_string(run));
        for (int step = 0; step < 25; ++step) {
            const auto& cell = layout.cells[static_cast<std::size_t>(random.next(layout.cells.size()))];
            const auto axis = random.next(2) == 0 ? GridAxis::Columns : GridAxis::Rows;
            const auto cellID = cell.id;

            const auto pick = random.next(10);
            if (pick < 5) {
                if (auto result = GridEngine::split(layout, cellID, axis)) layout = result->layout;
            } else if (pick < 8) {
                if (auto outcome = GridEngine::close(layout, cellID);
                    auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome)) {
                    layout = removed->layout;
                }
            } else {
                const auto boundary = static_cast<int>(random.next(layout.tracks(axis).size()));
                const double delta = (static_cast<double>(random.next(2001)) - 1000) / 5000;
                layout = GridEngine::resize(layout, axis, boundary, delta, 0.02);
            }

            const auto validated = GridEngine::validate(layout);
            INFO("run " << run << ", étape " << step << " : " << validated.message());
            REQUIRE(validated.ok());

            // La somme des surfaces des cellules couvre exactement la surface disponible.
            double area = 0;
            for (const auto& c : layout.cells) area += layout.width(c) * layout.height(c);
            INFO("run " << run << ", étape " << step << " : surface " << area);
            REQUIRE(isApprox(area, 1, 1e-9));
        }
    }
}
