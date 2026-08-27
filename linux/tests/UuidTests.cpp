#include "support/Uuid.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

using namespace termix;

TEST_CASE("Un UUID aléatoire s'écrit sur 36 caractères en majuscules", "[Uuid]") {
    const auto id = Uuid::random();
    const auto text = id.string();

    REQUIRE(text.size() == 36);
    for (const char c : text) {
        REQUIRE_FALSE((c >= 'a' && c <= 'z'));
    }
    REQUIRE(text[8] == '-');
    REQUIRE(text[13] == '-');
    REQUIRE(text[18] == '-');
    REQUIRE(text[23] == '-');
}

TEST_CASE("Deux UUID aléatoires diffèrent", "[Uuid]") {
    REQUIRE(Uuid::random() != Uuid::random());
}

TEST_CASE("Le format minuscule se relit — insensible à la casse comme UUID(uuidString:)", "[Uuid]") {
    const auto parsed = Uuid::parse("8d2c5e1a-0000-4000-8000-000000000001");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->string() == "8D2C5E1A-0000-4000-8000-000000000001");
}

TEST_CASE("Le format majuscule se relit à l'identique", "[Uuid]") {
    const auto parsed = Uuid::parse("8D2C5E1A-0000-4000-8000-000000000001");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->string() == "8D2C5E1A-0000-4000-8000-000000000001");
}

TEST_CASE("Une longueur incorrecte est refusée", "[Uuid]") {
    REQUIRE_FALSE(Uuid::parse("").has_value());
    REQUIRE_FALSE(Uuid::parse("8D2C5E1A-0000-4000-8000-00000000000").has_value());
    REQUIRE_FALSE(Uuid::parse("8D2C5E1A-0000-4000-8000-0000000000011").has_value());
}

TEST_CASE("Des tirets déplacés sont refusés", "[Uuid]") {
    REQUIRE_FALSE(Uuid::parse("8D2C5E1A00004000800000000000001-").has_value());
}

TEST_CASE("Un chiffre hors hexadécimal est refusé", "[Uuid]") {
    REQUIRE_FALSE(Uuid::parse("ZZZZZZZZ-0000-4000-8000-000000000001").has_value());
}

TEST_CASE("La sérialisation JSON produit une chaîne en majuscules", "[Uuid][json]") {
    const auto id = *Uuid::parse("8d2c5e1a-0000-4000-8000-000000000001");
    const nlohmann::json json = id;

    REQUIRE(json.is_string());
    REQUIRE(json.get<std::string>() == "8D2C5E1A-0000-4000-8000-000000000001");
}

TEST_CASE("La désérialisation JSON accepte n'importe quelle casse", "[Uuid][json]") {
    const nlohmann::json json = "8d2c5e1a-0000-4000-8000-000000000001";
    const auto id = json.get<Uuid>();

    REQUIRE(id.string() == "8D2C5E1A-0000-4000-8000-000000000001");
}

TEST_CASE("Un UUID illisible dans le JSON lève une exception", "[Uuid][json]") {
    const nlohmann::json json = "pas-un-uuid";
    REQUIRE_THROWS(json.get<Uuid>());
}

TEST_CASE("L'ordre est total et stable — utile comme clé de tri", "[Uuid]") {
    const auto a = *Uuid::parse("00000000-0000-4000-8000-000000000001");
    const auto b = *Uuid::parse("00000000-0000-4000-8000-000000000002");

    REQUIRE(a < b);
    REQUIRE_FALSE(b < a);
    REQUIRE(a == a);
}
