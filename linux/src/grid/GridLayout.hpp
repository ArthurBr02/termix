#pragma once

#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Axe de pistes manipulé par une opération de grille.
///
/// Le nom désigne le tableau de pistes touché, pas la direction visuelle du séparateur — c'est la
/// seule convention qui reste sans ambiguïté quand on parle de « scission verticale ».
/// `Columns` : on insère une colonne, la nouvelle cellule apparaît **à droite**.
/// `Rows` : on insère une ligne, la nouvelle cellule apparaît **en dessous**.
enum class GridAxis { Columns, Rows };

inline constexpr std::array<GridAxis, 2> kAllGridAxes{GridAxis::Columns, GridAxis::Rows};

[[nodiscard]] std::string toString(GridAxis axis);

/// Une cellule de la grille, exprimée en indices de pistes façon CSS Grid.
struct GridCell {
    Uuid id = Uuid::random();
    int col = 0;
    int row = 0;
    int colSpan = 1;
    int rowSpan = 1;

    /// Indice de piste suivant la dernière occupée, à droite.
    [[nodiscard]] int colEnd() const { return col + colSpan; }
    /// Indice de piste suivant la dernière occupée, en bas.
    [[nodiscard]] int rowEnd() const { return row + rowSpan; }

    [[nodiscard]] int start(GridAxis axis) const { return axis == GridAxis::Columns ? col : row; }
    [[nodiscard]] int span(GridAxis axis) const { return axis == GridAxis::Columns ? colSpan : rowSpan; }
    [[nodiscard]] int end(GridAxis axis) const { return start(axis) + span(axis); }

    void shift(GridAxis axis, int amount);
    void grow(GridAxis axis, int amount);
    void setStart(GridAxis axis, int value);
    void setSpan(GridAxis axis, int value);

    friend bool operator==(const GridCell&, const GridCell&) = default;
};

void to_json(nlohmann::json& json, const GridCell& cell);
void from_json(const nlohmann::json& json, GridCell& cell);

/// Origine et taille en fractions, prêtes à être multipliées par la taille du conteneur.
struct GridFrame {
    double x = 0, y = 0, width = 0, height = 0;
    friend bool operator==(const GridFrame&, const GridFrame&) = default;
};

/// Disposition réutilisable : des pistes fractionnaires et des cellules qui les occupent.
///
/// `columns` et `rows` sont des fractions de la surface disponible, chacune sommant à 1. Aucune
/// dimension en points n'apparaît ici : la disposition doit survivre à un changement d'écran.
struct GridLayout {
    Uuid id = Uuid::random();
    std::string name;
    std::vector<double> columns;
    std::vector<double> rows;
    std::vector<GridCell> cells;

    /// Grille d'une seule cellule occupant tout l'espace.
    [[nodiscard]] static GridLayout single(
        std::string name = "Plein écran", Uuid id = Uuid::random(), Uuid cellID = Uuid::random()
    );

    [[nodiscard]] const std::vector<double>& tracks(GridAxis axis) const {
        return axis == GridAxis::Columns ? columns : rows;
    }
    void setTracks(std::vector<double> tracks, GridAxis axis);

    /// `nullptr` si aucune cellule ne porte cet identifiant.
    [[nodiscard]] const GridCell* find(const Uuid& cellID) const;

    /// Fraction de largeur occupée par la cellule.
    [[nodiscard]] double width(const GridCell& cell) const;
    /// Fraction de hauteur occupée par la cellule.
    [[nodiscard]] double height(const GridCell& cell) const;
    [[nodiscard]] double extent(const GridCell& cell, GridAxis axis) const {
        return axis == GridAxis::Columns ? width(cell) : height(cell);
    }

    [[nodiscard]] GridFrame fractionalFrame(const GridCell& cell) const;

    friend bool operator==(const GridLayout&, const GridLayout&) = default;
};

void to_json(nlohmann::json& json, const GridLayout& layout);
void from_json(const nlohmann::json& json, GridLayout& layout);

/// Violation d'un invariant de grille.
///
/// Chaque cas nomme précisément ce qui est cassé : ces erreurs servent d'abord aux tests, où un
/// message vague coûte cher à diagnostiquer.
struct GridLayoutError {
    enum class Kind {
        EmptyTracks,
        NonPositiveTrack,
        TracksDoNotSumToOne,
        NoCells,
        DuplicateCellID,
        InvalidSpan,
        CellOutOfBounds,
        OverlappingCells,
        UncoveredSlot,
        RedundantTrackBoundary,
    };

    Kind kind;
    std::optional<GridAxis> axis;
    int index = 0;
    double value = 0;
    double sum = 0;
    std::optional<Uuid> cellID;
    int span = 0;
    int col = 0;
    int row = 0;
    int boundary = 0;

    friend bool operator==(const GridLayoutError&, const GridLayoutError&) = default;

    [[nodiscard]] static GridLayoutError emptyTracks(GridAxis axis);
    [[nodiscard]] static GridLayoutError nonPositiveTrack(GridAxis axis, int index, double value);
    [[nodiscard]] static GridLayoutError tracksDoNotSumToOne(GridAxis axis, double sum);
    [[nodiscard]] static GridLayoutError noCells();
    [[nodiscard]] static GridLayoutError duplicateCellID(Uuid id);
    [[nodiscard]] static GridLayoutError invalidSpan(Uuid cellID, GridAxis axis, int span);
    [[nodiscard]] static GridLayoutError cellOutOfBounds(Uuid cellID, GridAxis axis);
    [[nodiscard]] static GridLayoutError overlappingCells(int col, int row);
    [[nodiscard]] static GridLayoutError uncoveredSlot(int col, int row);
    [[nodiscard]] static GridLayoutError redundantTrackBoundary(GridAxis axis, int boundary);

    [[nodiscard]] std::string message() const;
};

/// Document `layouts.json`.
struct LayoutsDocument {
    static constexpr const char* filename = "layouts.json";
    static constexpr int currentSchemaVersion = 1;

    int schemaVersion = currentSchemaVersion;
    std::vector<GridLayout> layouts;
};

void to_json(nlohmann::json& json, const LayoutsDocument& document);
void from_json(const nlohmann::json& json, LayoutsDocument& document);

}  // namespace termix
