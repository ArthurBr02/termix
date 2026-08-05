#include "terminal/TypedLine.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace termix;

namespace {

using Lines = std::vector<std::string>;

/// Équivalent des octets bruts que les tests Swift passaient en `[UInt8]`.
std::string bytes(std::initializer_list<unsigned char> values) {
    std::string out;
    for (const auto value : values) out.push_back(static_cast<char>(value));
    return out;
}

}  // namespace

TEST_CASE("Une ligne validée est rendue, et le tampon repart vide", "[TypedLine]") {
    TypedLine line;
    REQUIRE(line.consume("rm -rf /var/log").empty());
    REQUIRE(line.text() == "rm -rf /var/log");
    REQUIRE(line.consume("\r") == Lines{"rm -rf /var/log"});
    REQUIRE(line.isEmpty());
}

TEST_CASE("Le saut de ligne vaut validation, comme le retour chariot", "[TypedLine]") {
    TypedLine line;
    REQUIRE(line.consume("uptime\n") == Lines{"uptime"});
}

TEST_CASE("Un collage de plusieurs lignes les rend toutes", "[TypedLine]") {
    TypedLine line;
    REQUIRE(line.consume("cd /tmp\nrm -rf cache\n") == Lines{"cd /tmp", "rm -rf cache"});
}

TEST_CASE("Un collage se terminant sans retour laisse la dernière ligne en cours", "[TypedLine]") {
    TypedLine line;
    REQUIRE(line.consume("cd /tmp\nrm -rf") == Lines{"cd /tmp"});
    REQUIRE(line.text() == "rm -rf");
}

TEST_CASE("Retour arrière", "[TypedLine]") {
    TypedLine line;
    line.consume("rmm");
    line.consume(bytes({0x7F}));
    REQUIRE(line.text() == "rm");
}

TEST_CASE("Un retour arrière efface un caractère, pas un octet", "[TypedLine]") {
    TypedLine line;
    line.consume("café");
    line.consume(bytes({0x7F}));
    REQUIRE(line.text() == "caf");
}

TEST_CASE("Ctrl-U et Ctrl-C vident la ligne", "[TypedLine]") {
    TypedLine line;
    line.consume("rm -rf /");
    line.consume(bytes({0x15}));
    REQUIRE(line.isEmpty());

    line.consume("rm -rf /");
    line.consume(bytes({0x03}));
    REQUIRE(line.isEmpty());
}

/// Une flèche ou un rappel d'historique modifient l'écran sans passer par nous : prétendre
/// connaître la ligne à ce moment-là ferait contrôler une commande qui n'est pas celle qui partira.
TEST_CASE("Une séquence d'échappement vide le tampon sans laisser ses octets", "[TypedLine]") {
    TypedLine line;
    line.consume("rm -rf");
    line.consume(bytes({0x1B, 0x5B, 0x41}));
    REQUIRE(line.isEmpty());

    line.consume("ls");
    REQUIRE(line.text() == "ls");
}

TEST_CASE("Une séquence SS3 — touche de fonction — ne laisse pas non plus de résidu", "[TypedLine]") {
    TypedLine line;
    line.consume(bytes({0x1B, 0x4F, 0x50}));
    line.consume("date");
    REQUIRE(line.text() == "date");
}

TEST_CASE("La touche Entrée après une flèche ne rend qu'une ligne vide", "[TypedLine]") {
    TypedLine line;
    line.consume(bytes({0x1B, 0x5B, 0x41}));
    REQUIRE(line.consume(bytes({0x0D})) == Lines{""});
}

TEST_CASE("Les autres caractères de contrôle n'entrent pas dans le texte", "[TypedLine]") {
    TypedLine line;
    line.consume("ls");
    line.consume(bytes({0x09, 0x0C}));
    line.consume("-l");
    REQUIRE(line.text() == "ls-l");
}

TEST_CASE("Accents et emoji traversent intacts", "[TypedLine]") {
    TypedLine line;
    REQUIRE(line.consume("echo « café ☕ »\r") == Lines{"echo « café ☕ »"});
}
