#include "grid/GridLayout.hpp"

#include <nlohmann/json.hpp>

#include <numeric>

namespace termix {

std::string toString(GridAxis axis) { return axis == GridAxis::Columns ? "columns" : "rows"; }

void GridCell::shift(GridAxis axis, int amount) {
    if (axis == GridAxis::Columns) col += amount; else row += amount;
}

void GridCell::grow(GridAxis axis, int amount) {
    if (axis == GridAxis::Columns) colSpan += amount; else rowSpan += amount;
}

void GridCell::setStart(GridAxis axis, int value) {
    if (axis == GridAxis::Columns) col = value; else row = value;
}

void GridCell::setSpan(GridAxis axis, int value) {
    if (axis == GridAxis::Columns) colSpan = value; else rowSpan = value;
}

void to_json(nlohmann::json& json, const GridCell& cell) {
    json = nlohmann::json{
        {"id", cell.id}, {"col", cell.col}, {"row", cell.row},
        {"colSpan", cell.colSpan}, {"rowSpan", cell.rowSpan},
    };
}

void from_json(const nlohmann::json& json, GridCell& cell) {
    cell.id = json.at("id").get<Uuid>();
    cell.col = json.at("col").get<int>();
    cell.row = json.at("row").get<int>();
    cell.colSpan = json.at("colSpan").get<int>();
    cell.rowSpan = json.at("rowSpan").get<int>();
}

GridLayout GridLayout::single(std::string name, Uuid id, Uuid cellID) {
    GridLayout layout;
    layout.id = id;
    layout.name = std::move(name);
    layout.columns = {1};
    layout.rows = {1};
    GridCell cell;
    cell.id = cellID;
    cell.col = 0;
    cell.row = 0;
    layout.cells = {cell};
    return layout;
}

void GridLayout::setTracks(std::vector<double> tracks, GridAxis axis) {
    if (axis == GridAxis::Columns) columns = std::move(tracks); else rows = std::move(tracks);
}

const GridCell* GridLayout::find(const Uuid& cellID) const {
    for (const auto& cell : cells) {
        if (cell.id == cellID) return &cell;
    }
    return nullptr;
}

double GridLayout::width(const GridCell& cell) const {
    return std::accumulate(columns.begin() + cell.col, columns.begin() + cell.colEnd(), 0.0);
}

double GridLayout::height(const GridCell& cell) const {
    return std::accumulate(rows.begin() + cell.row, rows.begin() + cell.rowEnd(), 0.0);
}

GridFrame GridLayout::fractionalFrame(const GridCell& cell) const {
    return GridFrame{
        std::accumulate(columns.begin(), columns.begin() + cell.col, 0.0),
        std::accumulate(rows.begin(), rows.begin() + cell.row, 0.0),
        width(cell),
        height(cell),
    };
}

void to_json(nlohmann::json& json, const GridLayout& layout) {
    json = nlohmann::json{
        {"id", layout.id}, {"name", layout.name}, {"columns", layout.columns},
        {"rows", layout.rows}, {"cells", layout.cells},
    };
}

void from_json(const nlohmann::json& json, GridLayout& layout) {
    layout.id = json.at("id").get<Uuid>();
    layout.name = json.at("name").get<std::string>();
    layout.columns = json.at("columns").get<std::vector<double>>();
    layout.rows = json.at("rows").get<std::vector<double>>();
    layout.cells = json.at("cells").get<std::vector<GridCell>>();
}

namespace {

GridLayoutError make(
    GridLayoutError::Kind kind,
    std::optional<GridAxis> axis = std::nullopt,
    int index = 0,
    double value = 0,
    double sum = 0,
    std::optional<Uuid> cellID = std::nullopt,
    int span = 0,
    int col = 0,
    int row = 0,
    int boundary = 0
) {
    return GridLayoutError{kind, axis, index, value, sum, cellID, span, col, row, boundary};
}

}  // namespace

GridLayoutError GridLayoutError::emptyTracks(GridAxis axis) {
    return make(Kind::EmptyTracks, axis);
}
GridLayoutError GridLayoutError::nonPositiveTrack(GridAxis axis, int index, double value) {
    return make(Kind::NonPositiveTrack, axis, index, value);
}
GridLayoutError GridLayoutError::tracksDoNotSumToOne(GridAxis axis, double sum) {
    return make(Kind::TracksDoNotSumToOne, axis, 0, 0, sum);
}
GridLayoutError GridLayoutError::noCells() { return make(Kind::NoCells); }
GridLayoutError GridLayoutError::duplicateCellID(Uuid id) {
    return make(Kind::DuplicateCellID, std::nullopt, 0, 0, 0, id);
}
GridLayoutError GridLayoutError::invalidSpan(Uuid cellID, GridAxis axis, int span) {
    return make(Kind::InvalidSpan, axis, 0, 0, 0, cellID, span);
}
GridLayoutError GridLayoutError::cellOutOfBounds(Uuid cellID, GridAxis axis) {
    return make(Kind::CellOutOfBounds, axis, 0, 0, 0, cellID);
}
GridLayoutError GridLayoutError::overlappingCells(int col, int row) {
    return make(Kind::OverlappingCells, std::nullopt, 0, 0, 0, std::nullopt, 0, col, row);
}
GridLayoutError GridLayoutError::uncoveredSlot(int col, int row) {
    return make(Kind::UncoveredSlot, std::nullopt, 0, 0, 0, std::nullopt, 0, col, row);
}
GridLayoutError GridLayoutError::redundantTrackBoundary(GridAxis axis, int boundary) {
    return make(Kind::RedundantTrackBoundary, axis, 0, 0, 0, std::nullopt, 0, 0, 0, boundary);
}

void to_json(nlohmann::json& json, const LayoutsDocument& document) {
    json = nlohmann::json{{"schemaVersion", document.schemaVersion}, {"layouts", document.layouts}};
}

void from_json(const nlohmann::json& json, LayoutsDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.layouts = json.at("layouts").get<std::vector<GridLayout>>();
}

std::string GridLayoutError::message() const {
    switch (kind) {
    case Kind::EmptyTracks:
        return "aucune piste sur l'axe " + toString(*axis);
    case Kind::NonPositiveTrack:
        return "piste " + toString(*axis) + "[" + std::to_string(index) + "] de fraction non strictement positive (" +
               std::to_string(value) + ")";
    case Kind::TracksDoNotSumToOne:
        return "les pistes " + toString(*axis) + " somment à " + std::to_string(sum) + " au lieu de 1";
    case Kind::NoCells:
        return "grille sans cellule";
    case Kind::DuplicateCellID:
        return "identifiant de cellule en double : " + cellID->string();
    case Kind::InvalidSpan:
        return "cellule " + cellID->string() + " : span " + toString(*axis) + " invalide (" + std::to_string(span) + ")";
    case Kind::CellOutOfBounds:
        return "cellule " + cellID->string() + " hors des pistes " + toString(*axis);
    case Kind::OverlappingCells:
        return "recouvrement en (" + std::to_string(col) + ", " + std::to_string(row) + ")";
    case Kind::UncoveredSlot:
        return "emplacement (" + std::to_string(col) + ", " + std::to_string(row) + ") non couvert";
    case Kind::RedundantTrackBoundary:
        return "frontière " + toString(*axis) + " " + std::to_string(boundary) + " inutilisée : aucune cellule n'y commence";
    }
    return {};
}

}  // namespace termix
