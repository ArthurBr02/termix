#include "support/NaturalOrder.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace termix;

// Suite propre à Linux, sans jumelle Swift : côté macOS c'est `localizedStandardCompare` de
// Foundation qui rend ce service, et il n'y a rien à éprouver d'une fonction du système.
//
// Le contrat est en deux temps : la comparaison **principale** ignore casse et accents et lit les
// chiffres comme des nombres ; quand elle laisse deux libellés à égalité, les octets bruts
// départagent. Sans ce second temps l'ordre ne serait pas total, et `sort` rendrait un résultat
// dépendant de l'ordre d'entrée.

TEST_CASE("Les chiffres se comparent comme des nombres", "[NaturalOrder]") {
    REQUIRE(NaturalOrder::less("srv2", "srv10"));
    REQUIRE_FALSE(NaturalOrder::less("srv10", "srv2"));
    REQUIRE(NaturalOrder::less("srv9", "srv10"));
}

TEST_CASE("Les zéros de tête ne changent pas la valeur du nombre", "[NaturalOrder]") {
    // « srv007 » et « srv7 » désignent le même rang : seuls les octets bruts les départagent, donc
    // ils restent voisins au lieu d'encadrer « srv8 ».
    REQUIRE(NaturalOrder::less("srv007", "srv8"));
    REQUIRE(NaturalOrder::less("srv6", "srv007"));
}

TEST_CASE("La casse ne décide pas du rang", "[NaturalOrder]") {
    REQUIRE(NaturalOrder::less("acme", "Bravo"));
    REQUIRE(NaturalOrder::less("Acme", "bravo"));
    REQUIRE_FALSE(NaturalOrder::less("Bravo", "acme"));
}

TEST_CASE("Les accents se rangent à leur place", "[NaturalOrder]") {
    REQUIRE(NaturalOrder::less("Enzo", "Éole"));
    REQUIRE(NaturalOrder::less("Éole", "Fabien"));
}

TEST_CASE("Un préfixe précède le mot qu'il commence", "[NaturalOrder]") {
    REQUIRE(NaturalOrder::less("srv", "srv1"));
    REQUIRE(NaturalOrder::less("web", "web-01"));
}

TEST_CASE("L'ordre est total : deux libellés distincts sont toujours départagés", "[NaturalOrder]") {
    // Sans ce départage, `sort` rendrait un résultat dépendant de l'ordre d'entrée.
    REQUIRE(NaturalOrder::compare("Acme", "acme") != 0);
    REQUIRE(NaturalOrder::compare("éole", "Éole") != 0);
    REQUIRE(NaturalOrder::compare("srv007", "srv7") != 0);
    REQUIRE(NaturalOrder::compare("Acme", "Acme") == 0);
}

TEST_CASE("Le départage est antisymétrique", "[NaturalOrder]") {
    for (const auto& [a, b] : std::vector<std::pair<std::string, std::string>>{
             {"Acme", "acme"}, {"éole", "Éole"}, {"srv007", "srv7"}, {"web-1", "web-01"}
         }) {
        REQUIRE(NaturalOrder::compare(a, b) == -NaturalOrder::compare(b, a));
    }
}

TEST_CASE("Un tri complet donne l'ordre attendu", "[NaturalOrder]") {
    std::vector<std::string> names{"srv10", "Srv2", "web-01", "web-1", "Éole", "enzo", "srv1"};
    std::ranges::sort(names, [](const std::string& a, const std::string& b) {
        return NaturalOrder::less(a, b);
    });
    REQUIRE(names == std::vector<std::string>{"enzo", "Éole", "srv1", "Srv2", "srv10", "web-01", "web-1"});
}
