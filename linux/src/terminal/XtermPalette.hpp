#pragma once

#include <array>
#include <cstdint>

namespace termix {

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
    friend bool operator==(const Rgb&, const Rgb&) = default;
};

/// Palette xterm-256 : les 16 couleurs ANSI historiques, le cube 6×6×6 (16–231), la rampe de gris
/// (232–255). Type pur — le rendu (`TerminalWidget`) la convertit en `QColor`, elle n'en dépend pas.
[[nodiscard]] const std::array<Rgb, 256>& xtermPalette();

}  // namespace termix
