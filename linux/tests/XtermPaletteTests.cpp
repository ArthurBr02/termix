#include "terminal/XtermPalette.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace termix;

TEST_CASE("Les seize premières couleurs sont la palette ANSI d'xterm", "[XtermPalette]") {
    const auto& palette = xtermPalette();
    REQUIRE(palette[0] == Rgb{0x00, 0x00, 0x00});   // noir
    REQUIRE(palette[1] == Rgb{0xCD, 0x00, 0x00});   // rouge
    REQUIRE(palette[7] == Rgb{0xE5, 0xE5, 0xE5});   // blanc atténué
    REQUIRE(palette[15] == Rgb{0xFF, 0xFF, 0xFF});  // blanc vif
}

TEST_CASE("Le cube 6×6×6 retombe sur les coins attendus", "[XtermPalette]") {
    const auto& palette = xtermPalette();
    REQUIRE(palette[16] == Rgb{0, 0, 0});      // coin noir du cube
    REQUIRE(palette[21] == Rgb{0, 0, 255});    // bleu pur
    REQUIRE(palette[46] == Rgb{0, 255, 0});    // vert pur
    REQUIRE(palette[196] == Rgb{255, 0, 0});   // rouge pur
    REQUIRE(palette[231] == Rgb{255, 255, 255});  // coin blanc du cube
}

TEST_CASE("La rampe de gris va de 8 à 238 par pas de 10", "[XtermPalette]") {
    const auto& palette = xtermPalette();
    REQUIRE(palette[232] == Rgb{8, 8, 8});
    REQUIRE(palette[243] == Rgb{118, 118, 118});
    REQUIRE(palette[255] == Rgb{238, 238, 238});
}

TEST_CASE("La palette est stable d'un appel à l'autre", "[XtermPalette]") {
    REQUIRE(&xtermPalette() == &xtermPalette());
}
