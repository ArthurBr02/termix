#include "snippets/SnippetTemplate.hpp"
#include "support/FuzzyMatch.hpp"

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>
#include <vector>

using namespace termix;

using Names = std::vector<std::string>;

// MARK: - Repérage des variables

TEST_CASE("Variables dans l'ordre d'apparition, sans doublon", "[SnippetTemplate]") {
    const std::string body = "ssh {{hôte}} -- systemctl restart {{service}} && echo {{service}}";
    REQUIRE(SnippetTemplate::variables(body) == Names{"hôte", "service"});
}

TEST_CASE("Les espaces autour du nom sont ignorés", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::variables("tail -f {{ fichier }}") == Names{"fichier"});
}

TEST_CASE("Un corps sans variable n'en déclare aucune", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::variables("uptime").empty());
}

TEST_CASE("Une accolade jamais refermée n'est pas une variable", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::variables("echo {{oups").empty());
    REQUIRE(SnippetTemplate::render("echo {{oups", {{"oups", "x"}}) == "echo {{oups");
}

TEST_CASE("Un trou sans nom est du texte", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::variables("echo {{}} {{  }}").empty());
    REQUIRE(SnippetTemplate::render("echo {{}}", {}) == "echo {{}}");
}

// MARK: - Substitution

TEST_CASE("Substitution simple, y compris répétée", "[SnippetTemplate]") {
    const std::string body = "systemctl restart {{service}} && systemctl status {{service}}";
    REQUIRE(SnippetTemplate::render(body, {{"service", "nginx"}}) ==
            "systemctl restart nginx && systemctl status nginx");
}

TEST_CASE("Deux variables collées", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::render("{{a}}{{b}}", {{"a", "x"}, {"b", "y"}}) == "xy");
}

/// Un `rm -rf {{chemin}}` devenu `rm -rf ` est bien pire que la commande qui échoue.
TEST_CASE("Une variable sans valeur reste visible", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::render("rm -rf {{chemin}}", {}) == "rm -rf {{chemin}}");
    REQUIRE(SnippetTemplate::render("rm -rf {{chemin}}", {{"chemin", ""}}) == "rm -rf {{chemin}}");
}

TEST_CASE("La substitution ne se relit pas elle-même", "[SnippetTemplate]") {
    const auto rendered = SnippetTemplate::render("echo {{a}}", {{"a", "{{b}}"}, {"b", "surprise"}});
    REQUIRE(rendered == "echo {{b}}");
}

TEST_CASE("Le texte autour est conservé au caractère près", "[SnippetTemplate]") {
    const std::string body = "  cd {{dir}} && ls -la # note\n";
    REQUIRE(SnippetTemplate::render(body, {{"dir", "/var/log"}}) ==
            "  cd /var/log && ls -la # note\n");
}

TEST_CASE("Accents et espaces dans les valeurs traversent intacts", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::render("echo {{msg}}", {{"msg", "café ☕"}}) == "echo café ☕");
}

// Équivalent de « Le snippet expose ses variables » : côté C++, Snippet n'existe pas encore
// (support/JsonStore le porte, avec les autres documents) ; le comportement testé ici est celui
// dont Snippet::variables ne fera qu'appeler SnippetTemplate::variables.
TEST_CASE("Le corps d'un snippet expose ses variables", "[SnippetTemplate]") {
    REQUIRE(SnippetTemplate::variables("systemctl restart {{service}}") == Names{"service"});
}

// MARK: - FuzzyMatch

TEST_CASE("Une saisie vide correspond à tout", "[FuzzyMatch]") {
    REQUIRE(FuzzyMatch::score("", "web-01") == 0);
}

TEST_CASE("Sous-suite reconnue", "[FuzzyMatch]") {
    REQUIRE(FuzzyMatch::score("wb", "web-01").has_value());
    REQUIRE(FuzzyMatch::score("w01", "web-01").has_value());
}

TEST_CASE("Lettres absentes ou dans le désordre : pas de correspondance", "[FuzzyMatch]") {
    REQUIRE_FALSE(FuzzyMatch::score("xyz", "web-01").has_value());
    REQUIRE_FALSE(FuzzyMatch::score("bw", "web-01").has_value());
}

TEST_CASE("Insensible à la casse et aux accents", "[FuzzyMatch]") {
    REQUIRE(FuzzyMatch::score("CAFE", "café-prod").has_value());
    REQUIRE(FuzzyMatch::score("déploi", "Deploiement").has_value());
}

TEST_CASE("Un début de mot l'emporte sur une lettre au milieu", "[FuzzyMatch]") {
    const auto atWordStart = FuzzyMatch::score("db", "docker-build");
    const auto inTheMiddle = FuzzyMatch::score("db", "adbmonitor");
    REQUIRE(atWordStart.has_value());
    REQUIRE(inTheMiddle.has_value());
    REQUIRE(*atWordStart > *inTheMiddle);
}

TEST_CASE("Un préfixe l'emporte sur une correspondance éparpillée", "[FuzzyMatch]") {
    const auto prefix = FuzzyMatch::score("web", "web-01");
    const auto scattered = FuzzyMatch::score("web", "w-e-b-serveur");
    REQUIRE(prefix.has_value());
    REQUIRE(scattered.has_value());
    REQUIRE(*prefix > *scattered);
}

TEST_CASE("Des lettres consécutives valent mieux qu'espacées", "[FuzzyMatch]") {
    const auto consecutive = FuzzyMatch::score("prod", "prod-db");
    const auto spaced = FuzzyMatch::score("prod", "p.r.o.d");
    REQUIRE(consecutive.has_value());
    REQUIRE(spaced.has_value());
    REQUIRE(*consecutive > *spaced);
}

TEST_CASE("Un libellé vide ne correspond à rien", "[FuzzyMatch]") {
    REQUIRE_FALSE(FuzzyMatch::score("a", "").has_value());
}
