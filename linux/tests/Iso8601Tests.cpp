#include "support/Iso8601.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace termix;

TEST_CASE("Format d'une date connue", "[Iso8601]") {
    REQUIRE(Iso8601::format(1700000000) == "2023-11-14T22:13:20Z");
}

TEST_CASE("Aller-retour format/parse", "[Iso8601]") {
    const auto parsed = Iso8601::parse("2023-11-14T22:13:20Z");
    REQUIRE(parsed.has_value());
    REQUIRE(*parsed == 1700000000);
    REQUIRE(Iso8601::format(*parsed) == "2023-11-14T22:13:20Z");
}

TEST_CASE("L'époque de référence d'Apple convertie en Unix", "[Iso8601]") {
    // 721692800 secondes depuis 2001-01-01 correspond à 2023-11-14T22:13:20Z.
    const auto unix = Iso8601::appleReferenceDateOffset + 721692800;
    REQUIRE(Iso8601::format(unix) == "2023-11-14T22:13:20Z");
}

TEST_CASE("Un texte de mauvaise longueur est refusé", "[Iso8601]") {
    REQUIRE_FALSE(Iso8601::parse("").has_value());
    REQUIRE_FALSE(Iso8601::parse("2023-11-14T22:13:20").has_value());
    REQUIRE_FALSE(Iso8601::parse("hier").has_value());
}

TEST_CASE("Des séparateurs déplacés sont refusés", "[Iso8601]") {
    REQUIRE_FALSE(Iso8601::parse("2023/11/14T22:13:20Z").has_value());
}
