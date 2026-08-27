#include "terminal/Scrollback.hpp"

#include <algorithm>
#include <cstring>

namespace termix {

void Scrollback::pushLine(int cols, const VTermScreenCell* cells) {
    if (cols <= 0) return;
    rows_.emplace_back(cells, cells + cols);
    if (rows_.size() > maxRows) rows_.pop_front();
}

bool Scrollback::popLine(int cols, VTermScreenCell* cells) {
    if (rows_.empty()) return false;
    const Row row = std::move(rows_.back());
    rows_.pop_back();

    const size_t toCopy = std::min(row.size(), static_cast<size_t>(cols));
    std::memcpy(cells, row.data(), toCopy * sizeof(VTermScreenCell));

    for (size_t col = toCopy; col < static_cast<size_t>(cols); ++col) {
        VTermScreenCell blank{};
        blank.chars[0] = 0;
        blank.width = 1;
        blank.fg.type = VTERM_COLOR_DEFAULT_FG;
        blank.bg.type = VTERM_COLOR_DEFAULT_BG;
        cells[col] = blank;
    }
    return true;
}

void Scrollback::clear() { rows_.clear(); }

const Scrollback::Row& Scrollback::rowFromScreen(size_t index) const { return rows_[rows_.size() - 1 - index]; }

std::u32string plainText(std::span<const VTermScreenCell> row) {
    std::u32string text;
    text.reserve(row.size());
    for (const auto& cell : row) {
        if (cell.width == 0) continue;  // cellule de continuation d'un caractère large
        text.push_back(cell.chars[0] == 0 ? U' ' : static_cast<char32_t>(cell.chars[0]));
    }
    while (!text.empty() && text.back() == U' ') text.pop_back();
    return text;
}

}  // namespace termix
