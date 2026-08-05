#include "support/Result.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace termix;

namespace {

/// Erreur de test, dans la forme que le port impose : une struct qui sait se dire.
struct SampleError {
    std::string detail;

    [[nodiscard]] std::string message() const { return "échec : " + detail; }
};

using StringResult = Result<std::string, SampleError>;

}  // namespace

TEST_CASE("Un résultat valide porte sa valeur", "[Result]") {
    StringResult result{std::string{"px1.example"}};

    REQUIRE(result.ok());
    REQUIRE(static_cast<bool>(result));
    REQUIRE(result.value() == "px1.example");
    REQUIRE(result.message().empty());
}

TEST_CASE("Un résultat en erreur porte son message présentable", "[Result]") {
    StringResult result = fail(SampleError{"hôte introuvable"});

    REQUIRE_FALSE(result.ok());
    REQUIRE_FALSE(static_cast<bool>(result));
    REQUIRE(result.error().detail == "hôte introuvable");
    REQUIRE(result.message() == "échec : hôte introuvable");
}

TEST_CASE("Le repli ne consulte jamais l'erreur", "[Result]") {
    StringResult ok{std::string{"retenu"}};
    StringResult failed = fail(SampleError{"peu importe"});

    REQUIRE(ok.valueOr("repli") == "retenu");
    REQUIRE(failed.valueOr("repli") == "repli");
}

TEST_CASE("Valeur et erreur du même type ne se confondent pas", "[Result]") {
    // Le piège que `std::variant<T, E>` nu ne saurait pas éviter.
    struct TextError {
        std::string text;
        [[nodiscard]] std::string message() const { return text; }
    };

    Result<std::string, TextError> held{std::string{"une valeur"}};
    Result<std::string, TextError> failed = fail(TextError{"une erreur"});

    REQUIRE(held.ok());
    REQUIRE(held.value() == "une valeur");
    REQUIRE_FALSE(failed.ok());
    REQUIRE(failed.error().text == "une erreur");
}

TEST_CASE("Une opération sans valeur de retour réussit ou échoue", "[Result]") {
    Result<void, SampleError> done = Result<void, SampleError>::success();
    Result<void, SampleError> refused = fail(SampleError{"écriture refusée"});

    REQUIRE(done.ok());
    REQUIRE(done.message().empty());
    REQUIRE_FALSE(refused.ok());
    REQUIRE(refused.message() == "échec : écriture refusée");
}

TEST_CASE("La valeur est modifiable en place", "[Result]") {
    StringResult result{std::string{"px1"}};
    result.value() += ".example";

    REQUIRE(result.value() == "px1.example");
}
