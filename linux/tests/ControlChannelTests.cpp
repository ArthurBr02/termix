#include "ssh/ControlChannelRunner.hpp"

#include "ssh/SSHCommandBuilder.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>

#include <optional>
#include <string>

using namespace termix;

// Ces tests lancent un vrai `/usr/bin/ssh`, mais **ne touchent jamais au réseau** : sans maître de
// multiplexage, le `ProxyCommand=/usr/bin/false` de l'endpoint fait échouer la connexion sur place.
// C'est précisément la propriété qu'on veut éprouver.

namespace {

QCoreApplication& application() {
    static int argc = 1;
    static char name[] = "termix_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
    return app;
}

/// Adresse de documentation (TEST-NET-3, RFC 5737) : non routable, donc si jamais le
/// `ProxyCommand` cessait de jouer son rôle, le test le dirait en s'éternisant.
constexpr const char* unreachable = "198.51.100.7";

ControlChannel makeChannel(const std::string& socketDirectory = "/tmp/termix-tests-absent") {
    TermixHost host;
    host.name = "Fantôme";
    host.hostName = unreachable;
    auto endpoint = SSHCommandBuilder::controlEndpoint(host, socketDirectory + "/%C");
    REQUIRE(endpoint.ok());
    return ControlChannel{endpoint.value()};
}

template <typename T>
T waitFor(const std::function<void(std::function<void(T)>)>& start) {
    application();
    QEventLoop loop;
    std::optional<T> captured;
    start([&](T value) {
        captured = std::move(value);
        loop.quit();
    });
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    loop.exec();
    REQUIRE(captured.has_value());
    return std::move(*captured);
}

using RunResult = Result<ControlChannel::Output, ControlChannel::ChannelError>;

}  // namespace

TEST_CASE("Sans maître, la sonde répond non", "[ControlChannel]") {
    const auto channel = makeChannel();
    const bool alive = waitFor<bool>([&](auto done) { channel.probe(done); });
    REQUIRE_FALSE(alive);
}

TEST_CASE("Sans maître, une commande répond « indisponible » sans se connecter", "[ControlChannel]") {
    // Le point non négociable du canal : pas de connexion de secours. Une connexion neuve
    // rejouerait la 2FA ou ferait clignoter une clé FIDO sur un simple clic dans l'app.
    QElapsedTimer started;
    started.start();

    const auto channel = makeChannel();
    const auto result = waitFor<RunResult>([&](auto done) { channel.run("uptime", done); });

    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ControlChannel::ChannelError::unavailable());
    // Un aller-retour réseau vers une adresse non routable prendrait des dizaines de secondes.
    REQUIRE(started.elapsed() < 3000);
}

TEST_CASE("Une écriture sans maître échoue avant d'avoir touché quoi que ce soit", "[ControlChannel]") {
    const auto channel = makeChannel();
    const auto result = waitFor<RunResult>([&](auto done) {
        channel.write(QByteArray("contenu"), "/etc/cron.d/termix", ControlChannel::defaultTimeoutMs, done);
    });
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ControlChannel::ChannelError::unavailable());
}

TEST_CASE("Le message d'erreur explique quoi faire", "[ControlChannel]") {
    // Il apparaît tel quel dans l'interface : « code 255 » n'aiderait personne.
    const auto message = ControlChannel::ChannelError::unavailable().message();
    REQUIRE(message.find("session") != std::string::npos);
}
