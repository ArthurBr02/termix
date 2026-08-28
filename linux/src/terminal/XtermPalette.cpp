#include "terminal/XtermPalette.hpp"

// libstdc++ ne les tire pas par transitivité, contrairement à libc++ : sans ça, `size_t` et
// `uint8_t` nus ne compilent pas avec GCC.
#include <cstddef>
#include <cstdint>

namespace termix {

namespace {

/// Niveaux du cube 6×6×6, formule standard xterm : 0 reste noir, les cinq suivants montent par
/// pas de 40 à partir de 55.
constexpr std::array<uint8_t, 6> kCubeLevels = {0, 95, 135, 175, 215, 255};

std::array<Rgb, 256> makePalette() {
    std::array<Rgb, 256> palette{};

    // 0–15 : les seize couleurs ANSI historiques d'xterm.
    constexpr std::array<Rgb, 16> ansi = {{
        {0x00, 0x00, 0x00}, {0xCD, 0x00, 0x00}, {0x00, 0xCD, 0x00}, {0xCD, 0xCD, 0x00},
        {0x00, 0x00, 0xEE}, {0xCD, 0x00, 0xCD}, {0x00, 0xCD, 0xCD}, {0xE5, 0xE5, 0xE5},
        {0x7F, 0x7F, 0x7F}, {0xFF, 0x00, 0x00}, {0x00, 0xFF, 0x00}, {0xFF, 0xFF, 0x00},
        {0x5C, 0x5C, 0xFF}, {0xFF, 0x00, 0xFF}, {0x00, 0xFF, 0xFF}, {0xFF, 0xFF, 0xFF},
    }};
    for (size_t i = 0; i < ansi.size(); ++i) palette[i] = ansi[i];

    // 16–231 : cube 6×6×6.
    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                const size_t index = 16 + static_cast<size_t>(36 * r + 6 * g + b);
                palette[index] = Rgb{kCubeLevels[static_cast<size_t>(r)], kCubeLevels[static_cast<size_t>(g)],
                                      kCubeLevels[static_cast<size_t>(b)]};
            }
        }
    }

    // 232–255 : rampe de gris, 24 pas de 8 à 238.
    for (int i = 0; i < 24; ++i) {
        const auto level = static_cast<uint8_t>(8 + i * 10);
        palette[232 + static_cast<size_t>(i)] = Rgb{level, level, level};
    }

    return palette;
}

}  // namespace

const std::array<Rgb, 256>& xtermPalette() {
    static const std::array<Rgb, 256> palette = makePalette();
    return palette;
}

}  // namespace termix
