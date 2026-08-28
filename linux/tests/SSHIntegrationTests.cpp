#include "sftp/SFTPService.hpp"
#include "ssh/ControlChannelRunner.hpp"
#include "ssh/ControlSocket.hpp"
#include "ssh/SSHCommandBuilder.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QProcess>
#include <QStringList>
#include <QTimer>

#include <optional>
#include <string>

using namespace termix;

// La recette de L3 et L4, celle qu'aucun bouchon ne remplace : un **vrai** `ssh` vers un **vrai**
// serveur, avec le multiplexage tel que Termix le pose. Elle éprouve la thèse architecturale du
// projet — le canal de contrôle et le SFTP se greffent sur la connexion du terminal, et sans elle
// ils ne font rien.
//
// La suite se saute d'elle-même quand `ssh localhost` ne passe pas sans mot de passe : c'est le cas
// sur un poste de développement ordinaire, et il n'y a rien à y installer de force.

namespace {

QCoreApplication& application() {
    static int argc = 1;
    static char name[] = "termix_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
    return app;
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
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);
    loop.exec();
    REQUIRE(captured.has_value());
    return std::move(*captured);
}

/// Vrai quand une connexion sans mot de passe vers `localhost` aboutit.
bool localhostReachable() {
    QProcess probe;
    probe.start(
        QString::fromStdString(SSHCommandBuilder::executable),
        {"-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=accept-new", "--", "localhost", "true"}
    );
    return probe.waitForFinished(10000) && probe.exitCode() == 0;
}

TermixHost localhostRecord() {
    TermixHost host;
    host.name = "boucle-locale";
    host.hostName = "localhost";
    return host;
}

/// Monte le maître de multiplexage comme le ferait une session de terminal, avec **les options de
/// Termix** et non des options inventées pour le test.
int openControlMaster(const std::string& controlPath) {
    QStringList arguments;
    for (const auto& option : SSHCommandBuilder::multiplexingOptions(controlPath)) {
        arguments << QString::fromStdString(option);
    }
    arguments << "-o" << "BatchMode=yes" << "--" << "localhost" << "true";

    QProcess master;
    master.start(QString::fromStdString(SSHCommandBuilder::executable), arguments);
    master.waitForFinished(15000);
    return master.exitCode();
}

void closeControlMaster(const std::string& controlPath) {
    QProcess exit;
    exit.start(
        QString::fromStdString(SSHCommandBuilder::executable),
        {"-o", QString("ControlPath=%1").arg(QString::fromStdString(controlPath)), "-O", "exit", "--",
         "localhost"}
    );
    exit.waitForFinished(10000);
}

}  // namespace

#define REQUIRE_LOCAL_SSH()                                                                       \
    application();                                                                                \
    if (!localhostReachable()) SKIP("ssh localhost sans mot de passe indisponible sur cette machine");

TEST_CASE("La ligne de commande de Termix ouvre bien un maître de multiplexage", "[SSHIntegration]") {
    REQUIRE_LOCAL_SSH();

    const auto controlPath = ControlSocket::prepared();
    REQUIRE(controlPath.ok());
    closeControlMaster(controlPath.value());

    REQUIRE(openControlMaster(controlPath.value()) == 0);

    const auto endpoint = SSHCommandBuilder::controlEndpoint(localhostRecord(), controlPath.value());
    REQUIRE(endpoint.ok());

    const ControlChannel channel(endpoint.value());
    REQUIRE(waitFor<bool>([&](auto done) { channel.probe(done); }));

    closeControlMaster(controlPath.value());
}

TEST_CASE("Une commande passe par le canal et rend la sortie du serveur", "[SSHIntegration]") {
    REQUIRE_LOCAL_SSH();

    const auto controlPath = ControlSocket::prepared();
    REQUIRE(controlPath.ok());
    REQUIRE(openControlMaster(controlPath.value()) == 0);

    const auto endpoint = SSHCommandBuilder::controlEndpoint(localhostRecord(), controlPath.value());
    REQUIRE(endpoint.ok());
    const ControlChannel channel(endpoint.value());

    using Answer = Result<ControlChannel::Output, ControlChannel::ChannelError>;
    const auto result = waitFor<Answer>([&](auto done) { channel.run("uname -s", done); });
    REQUIRE(result.ok());
    REQUIRE(result.value().text().find("Linux") != std::string::npos);

    closeControlMaster(controlPath.value());
}

TEST_CASE("Le SFTP se greffe sur la connexion du terminal", "[SSHIntegration]") {
    REQUIRE_LOCAL_SSH();

    const auto controlPath = ControlSocket::prepared();
    REQUIRE(controlPath.ok());
    REQUIRE(openControlMaster(controlPath.value()) == 0);

    auto service = SFTPService::create(localhostRecord(), controlPath.value());
    REQUIRE(service.ok());

    using Listing = Result<std::vector<SFTPService::Entry>, SFTPService::ServiceError>;
    const auto listed = waitFor<Listing>([&](auto done) { service.value()->listDirectory("/", done); });
    REQUIRE(listed.ok());

    bool sawUsr = false;
    for (const auto& entry : listed.value()) {
        if (entry.name == "usr") sawUsr = entry.isDirectory();
    }
    REQUIRE(sawUsr);

    closeControlMaster(controlPath.value());
}

TEST_CASE("Sans maître vivant, le canal et le SFTP refusent au lieu de se connecter", "[SSHIntegration]") {
    REQUIRE_LOCAL_SSH();

    // C'est la règle non négociable du projet : une connexion de secours rejouerait la 2FA ou ferait
    // clignoter une clé FIDO sur un simple clic. Le maître est donc explicitement fermé d'abord.
    const auto controlPath = ControlSocket::prepared();
    REQUIRE(controlPath.ok());
    REQUIRE(openControlMaster(controlPath.value()) == 0);
    closeControlMaster(controlPath.value());

    const auto endpoint = SSHCommandBuilder::controlEndpoint(localhostRecord(), controlPath.value());
    REQUIRE(endpoint.ok());

    const ControlChannel channel(endpoint.value());
    REQUIRE_FALSE(waitFor<bool>([&](auto done) { channel.probe(done); }));

    using Answer = Result<ControlChannel::Output, ControlChannel::ChannelError>;
    const auto command = waitFor<Answer>([&](auto done) { channel.run("uname -s", done); });
    REQUIRE_FALSE(command.ok());
    REQUIRE(command.error() == ControlChannel::ChannelError::unavailable());

    auto service = SFTPService::create(localhostRecord(), controlPath.value());
    REQUIRE(service.ok());
    using Listing = Result<std::vector<SFTPService::Entry>, SFTPService::ServiceError>;
    const auto listed = waitFor<Listing>([&](auto done) { service.value()->listDirectory("/", done); });
    REQUIRE_FALSE(listed.ok());
    REQUIRE(listed.error().kind == SFTPService::ServiceError::Kind::NoSession);
}

TEST_CASE("Un transfert aller-retour passe par le multiplexage", "[SSHIntegration]") {
    REQUIRE_LOCAL_SSH();

    const auto controlPath = ControlSocket::prepared();
    REQUIRE(controlPath.ok());
    REQUIRE(openControlMaster(controlPath.value()) == 0);

    auto service = SFTPService::create(localhostRecord(), controlPath.value());
    REQUIRE(service.ok());

    const std::string remote = "/tmp/termix-integration.bin";
    QByteArray payload;
    for (int i = 0; i < 70000; ++i) payload.append(static_cast<char>(i % 97));

    using Done = Result<void, SFTPService::ServiceError>;
    REQUIRE(waitFor<Done>([&](auto done) { service.value()->write(payload, remote, done); }).ok());

    using Content = Result<QByteArray, SFTPService::ServiceError>;
    const auto reread = waitFor<Content>([&](auto done) { service.value()->read(remote, done); });
    REQUIRE(reread.ok());
    REQUIRE(reread.value() == payload);

    SFTPService::Entry entry;
    entry.path = remote;
    REQUIRE(waitFor<Done>([&](auto done) { service.value()->remove(entry, done); }).ok());

    closeControlMaster(controlPath.value());
}
