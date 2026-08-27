#include "terminal/Osc7Parser.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace termix;

namespace {

HostDirectory directory(std::string host, std::string path) {
    return HostDirectory{std::move(host), std::move(path)};
}

}  // namespace

// MARK: - Formes nominales

TEST_CASE("Hôte et chemin simples", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://web-01.example.net/var/www") ==
            directory("web-01.example.net", "/var/www"));
}

TEST_CASE("Autorité vide — forme émise par la plupart des shells locaux", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file:///Users/arthur") == directory("", "/Users/arthur"));
}

TEST_CASE("Racine", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/") == directory("srv", "/"));
}

TEST_CASE("Schéma insensible à la casse", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("FiLe://srv/tmp") == directory("srv", "/tmp"));
}

// MARK: - Encodage

TEST_CASE("Espaces et accents pourcent-encodés", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/home/ar%20thur/Caf%C3%A9%20%E2%98%95") ==
            directory("srv", "/home/ar thur/Café ☕"));
}

TEST_CASE("UTF-8 brut non encodé — toléré, certains shells n'encodent pas", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/home/Café") == directory("srv", "/home/Café"));
}

TEST_CASE("Hôte pourcent-encodé", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://mac%20d'arthur/tmp") == directory("mac d'arthur", "/tmp"));
}

TEST_CASE("Échappement en minuscules", "[Osc7Parser]") {
    const auto parsed = Osc7Parser::parse("file://srv/tmp/caf%c3%a9");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->path == "/tmp/café");
}

TEST_CASE("Un %2F est refusé : aucun composant POSIX ne contient de barre oblique", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/a%2Fb").has_value());
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/a%2fb").has_value());
}

TEST_CASE("Séquence UTF-8 invalide", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/%FF%FE").has_value());
}

TEST_CASE("Échappements malformés", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/%zz").has_value());
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/%A").has_value());
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/%").has_value());
}

// MARK: - Terminateurs et préfixes

TEST_CASE("Terminateur BEL", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/tmp\x07") == directory("srv", "/tmp"));
}

TEST_CASE("Terminateur ST (ESC backslash)", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/tmp\x1B\\") == directory("srv", "/tmp"));
}

TEST_CASE("Retour chariot et espaces de fin", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("file://srv/tmp \r\n") == directory("srv", "/tmp"));
}

TEST_CASE("Charge utile incluant le code OSC", "[Osc7Parser]") {
    REQUIRE(Osc7Parser::parse("7;file://srv/tmp") == directory("srv", "/tmp"));
}

// MARK: - Rejets

TEST_CASE("Séquences tronquées", "[Osc7Parser]") {
    const auto payload = GENERATE(as<std::string_view>{}, "", "f", "fil", "file:", "file:/",
                                  "file://", "7;");
    CAPTURE(payload);
    REQUIRE_FALSE(Osc7Parser::parse(payload).has_value());
}

TEST_CASE("Autorité sans chemin", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("file://srv").has_value());
}

TEST_CASE("Autre schéma", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("http://srv/tmp").has_value());
    REQUIRE_FALSE(Osc7Parser::parse("/tmp").has_value());
}

TEST_CASE("Octet nul dans le chemin", "[Osc7Parser]") {
    REQUIRE_FALSE(Osc7Parser::parse("file://srv/tmp/a%00b").has_value());
}

TEST_CASE("Un chemin relatif ne peut pas exister — l'autorité absorberait tout", "[Osc7Parser]") {
    const auto parsed = Osc7Parser::parse("file://tmp/../etc");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->path == "/../etc");
}
