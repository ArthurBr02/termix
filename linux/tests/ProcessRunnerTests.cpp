#include "support/ProcessRunner.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace termix;

namespace {

/// `QProcess` a besoin d'une boucle d'événements : Catch2 n'en fournit pas, on en tient une pour
/// toute la suite.
QCoreApplication& application() {
    static int argc = 1;
    static char name[] = "termix_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
    return app;
}

/// Rend la main quand le rappel est arrivé — l'équivalent local du `await` des tests Swift.
Result<ProcessRunner::Output, ProcessRunner::RunError> runSync(
    const std::string& executable,
    const std::vector<std::string>& arguments,
    std::optional<QByteArray> input = std::nullopt,
    int timeoutMs = ProcessRunner::defaultTimeoutMs
) {
    application();
    QEventLoop loop;
    std::optional<Result<ProcessRunner::Output, ProcessRunner::RunError>> captured;
    ProcessRunner::run(
        executable, arguments, std::move(input), timeoutMs,
        [&](Result<ProcessRunner::Output, ProcessRunner::RunError> result) {
            captured = std::move(result);
            loop.quit();
        }
    );
    // Garde-fou : un rappel jamais émis doit faire échouer le test, pas le suspendre.
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    loop.exec();
    REQUIRE(captured.has_value());
    return std::move(*captured);
}

}  // namespace

TEST_CASE("Code de sortie et sortie standard", "[ProcessRunner]") {
    const auto result = runSync("/bin/sh", {"-c", "printf 'bonjour'; exit 3"});
    REQUIRE(result.ok());
    REQUIRE(result.value().status == 3);
    REQUIRE(result.value().outputText() == "bonjour");
    REQUIRE_FALSE(result.value().isSuccess());
}

TEST_CASE("Les deux sorties restent séparées", "[ProcessRunner]") {
    const auto result = runSync("/bin/sh", {"-c", "printf 'sortie'; printf 'erreur' >&2"});
    REQUIRE(result.ok());
    REQUIRE(result.value().outputText() == "sortie");
    REQUIRE(result.value().errorText() == "erreur");
}

TEST_CASE("L'entrée standard est alimentée", "[ProcessRunner]") {
    const auto result = runSync("/bin/cat", {}, QByteArray("contenu\n"));
    REQUIRE(result.ok());
    REQUIRE(result.value().outputText() == "contenu\n");
}

TEST_CASE("Sans entrée fournie, un lecteur ne reste pas bloqué", "[ProcessRunner]") {
    // Le canal d'écriture est fermé d'emblée : `cat` voit une fin de fichier immédiate. Sans ça, il
    // hériterait de l'entrée de l'app et attendrait indéfiniment.
    const auto result = runSync("/bin/cat", {});
    REQUIRE(result.ok());
    REQUIRE(result.value().isSuccess());
    REQUIRE(result.value().standardOutput.isEmpty());
}

TEST_CASE("Une grosse sortie ne bloque pas l'exécution", "[ProcessRunner]") {
    // La régression que cherche ce test : avec des tubes non lus pendant qu'on attend la mort du
    // processus, le tampon du noyau se remplit (64 Kio), le fils se suspend, et la commande ne se
    // termine jamais. `QProcess` vide au fil de l'eau depuis la boucle d'événements.
    const auto result = runSync("/bin/sh", {"-c", "yes 0123456789 | head -100000"}, std::nullopt, 20000);
    REQUIRE(result.ok());
    REQUIRE(result.value().isSuccess());
    REQUIRE(result.value().standardOutput.size() == 100000 * 11);
}

TEST_CASE("Une commande qui traîne est coupée", "[ProcessRunner]") {
    QElapsedTimer started;
    started.start();
    const auto result = runSync("/bin/sleep", {"30"}, std::nullopt, 300);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ProcessRunner::RunError::timedOut());
    REQUIRE(started.elapsed() < 5000);
}

TEST_CASE("Un exécutable absent est signalé, pas fatal", "[ProcessRunner]") {
    const auto result = runSync("/usr/bin/termix-nexiste-pas", {});
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error().kind == ProcessRunner::RunError::Kind::LaunchFailed);
}

TEST_CASE("Les arguments ne passent par aucun shell", "[ProcessRunner]") {
    // `QProcess` exécute directement : un point-virgule ou une substitution reste du texte.
    const auto result = runSync("/bin/echo", {"a; touch /tmp/termix-pwned", "$(id)"});
    REQUIRE(result.ok());
    REQUIRE(result.value().outputText() == "a; touch /tmp/termix-pwned $(id)\n");
    REQUIRE_FALSE(std::filesystem::exists("/tmp/termix-pwned"));
}
