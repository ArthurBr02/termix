#include "support/SleepWatcher.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDBusConnection>

using namespace termix;

// Suite propre à Linux, sans jumelle Swift : côté macOS le réveil arrive par
// `NSWorkspace.didWakeNotification`, une notification du système qu'il n'y a rien à éprouver.
//
// Ce qui s'éprouve ici est le **branchement** : sur une machine qui a logind, la connexion au signal
// doit réussir ; ailleurs, l'absence de bus doit se replier en silence au lieu de faire échouer
// l'ouverture de l'application. La réception d'un vrai `PrepareForSleep` demande une suspension
// réelle et reste hors de portée d'une suite automatique.

namespace {

QCoreApplication& application() {
    static int argc = 1;
    static char name[] = "termix_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
    return app;
}

}  // namespace

TEST_CASE("Le branchement suit la présence d'un bus système", "[SleepWatcher]") {
    application();
    const SleepWatcher watcher;

    if (QDBusConnection::systemBus().isConnected()) {
        // Machine avec logind : le signal doit être branché, sans quoi le réveil passerait inaperçu
        // et la reconnexion attendrait le backoff.
        REQUIRE(watcher.isAvailable());
    } else {
        REQUIRE_FALSE(watcher.isAvailable());
    }
}

TEST_CASE("Sans bus, la construction ne lève rien et n'empêche rien", "[SleepWatcher]") {
    // Le repli silencieux est le contrat : une machine sans logind — un conteneur, un BSD — doit
    // continuer à lancer Termix.
    application();
    REQUIRE_NOTHROW(SleepWatcher{});
}
