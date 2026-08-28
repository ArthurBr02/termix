#include "sftp/RemoteEditSession.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTimer>

#include <filesystem>
#include <fstream>
#include <optional>
#include <random>

using namespace termix;
namespace fs = std::filesystem;

// Suite propre à Linux, contre un vrai `sftp-server`. Ce qui s'éprouve ici est la détection de
// conflit et ses trois issues — écraser, reprendre, déposer une copie — c'est-à-dire ce qui décide
// du sort d'un fichier de configuration sur un serveur de production.

namespace {

std::string sftpServerPath() {
    for (const auto* candidate : {
             "/usr/libexec/sftp-server", "/usr/lib/openssh/sftp-server", "/usr/lib/ssh/sftp-server",
             "/usr/libexec/openssh/sftp-server",
         }) {
        if (fs::exists(candidate)) return candidate;
    }
    return {};
}

QCoreApplication& application() {
    static int argc = 1;
    static char name[] = "termix_tests";
    static char* argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
    return app;
}

fs::path temporaryDirectory() {
    std::random_device rd;
    const auto path = fs::temp_directory_path() / ("termix-edit-" + std::to_string(rd()));
    fs::create_directories(path);
    return path;
}

/// Fait tourner la boucle jusqu'à ce que la session quitte l'état `Uploading`.
RemoteEditSession::State settle(RemoteEditSession& session) {
    application();
    QEventLoop loop;
    QObject::connect(&session, &RemoteEditSession::stateChanged, &loop, [&] {
        if (session.state() != RemoteEditSession::State::Uploading) loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    if (session.state() != RemoteEditSession::State::Uploading) return session.state();
    loop.exec();
    return session.state();
}

RemoteEditSession* openSession(SFTPService& service, const std::string& path, const Uuid& hostID) {
    application();
    QEventLoop loop;
    RemoteEditSession* session = nullptr;

    SFTPService::Entry entry;
    entry.name = fs::path(path).filename().string();
    entry.path = path;

    // Les attributs réels d'abord : c'est eux que la session retient pour détecter un conflit.
    service.attributes(path, [&](auto found) {
        REQUIRE(found.ok());
        RemoteEditSession::open(found.value(), &service, hostID, [&](auto opened) {
            REQUIRE(opened.ok());
            session = opened.value();
            loop.quit();
        });
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();
    REQUIRE(session != nullptr);
    return session;
}

std::string readAll(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void writeAll(const std::string& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << content;
}

}  // namespace

// `application()` d'abord : une opération SFTP lancée hors d'une attente créerait son `QProcess`
// avant que `QCoreApplication` existe, et ses notifications de lecture ne seraient jamais armées.
#define REQUIRE_SFTP_SERVER()                                                        \
    application();                                                                   \
    const auto server = sftpServerPath();                                            \
    if (server.empty()) SKIP("sftp-server introuvable sur cette machine");

TEST_CASE("La copie locale reprend le contenu distant", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "config.yml").string();
    writeAll(remote, "clé: valeur\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());

    REQUIRE(session->state() == RemoteEditSession::State::Editing);
    REQUIRE(readAll(session->localPath().toStdString()) == "clé: valeur\n");
    // Le nom d'origine est conservé : c'est ce qui fait colorer la syntaxe par l'éditeur.
    REQUIRE(session->localPath().endsWith("config.yml"));

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Un enregistrement renvoie le fichier quand le serveur n'a pas bougé", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "note.txt").string();
    writeAll(remote, "avant\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());

    writeAll(session->localPath().toStdString(), "après\n");
    session->save();
    REQUIRE(settle(*session) == RemoteEditSession::State::Saved);
    REQUIRE(readAll(remote) == "après\n");

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Un fichier modifié côté serveur devient un conflit, pas un écrasement", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "partagé.conf").string();
    writeAll(remote, "version 1\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());

    // Quelqu'un d'autre écrit entre-temps. La taille change, donc la signature aussi.
    writeAll(remote, "version 2, écrite par un collègue\n");
    writeAll(session->localPath().toStdString(), "version 1 modifiée par moi\n");

    session->save();
    REQUIRE(settle(*session) == RemoteEditSession::State::Conflict);
    // Rien n'a été écrasé : c'est tout l'intérêt.
    REQUIRE(readAll(remote) == "version 2, écrite par un collègue\n");

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Première issue : écraser malgré le conflit", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "a.conf").string();
    writeAll(remote, "serveur\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());
    writeAll(remote, "serveur, modifié ailleurs\n");
    writeAll(session->localPath().toStdString(), "ma version\n");

    session->save();
    REQUIRE(settle(*session) == RemoteEditSession::State::Conflict);

    session->overwrite();
    REQUIRE(settle(*session) == RemoteEditSession::State::Saved);
    REQUIRE(readAll(remote) == "ma version\n");

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Deuxième issue : reprendre la version du serveur", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "b.conf").string();
    writeAll(remote, "serveur\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());
    writeAll(remote, "version du serveur qui gagne\n");
    writeAll(session->localPath().toStdString(), "ma version perdue\n");

    session->save();
    REQUIRE(settle(*session) == RemoteEditSession::State::Conflict);

    session->reload();
    application();
    QEventLoop loop;
    QObject::connect(session, &RemoteEditSession::stateChanged, &loop, [&] {
        if (session->state() == RemoteEditSession::State::Editing) loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();

    REQUIRE(session->state() == RemoteEditSession::State::Editing);
    REQUIRE(readAll(session->localPath().toStdString()) == "version du serveur qui gagne\n");
    REQUIRE(readAll(remote) == "version du serveur qui gagne\n");

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Troisième issue : déposer une copie sans rien écraser", "[RemoteEditSession]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto remote = (directory / "c.conf").string();
    writeAll(remote, "serveur\n");

    SFTPService service("test", server, {});
    auto* session = openSession(service, remote, Uuid::random());
    writeAll(remote, "intouchable\n");
    writeAll(session->localPath().toStdString(), "à côté\n");

    session->save();
    REQUIRE(settle(*session) == RemoteEditSession::State::Conflict);

    session->saveAsCopy();
    REQUIRE(settle(*session) == RemoteEditSession::State::Saved);
    REQUIRE(readAll(remote) == "intouchable\n");

    bool foundCopy = false;
    for (const auto& file : fs::directory_iterator(directory)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("c.conf.termix-")) {
            foundCopy = true;
            REQUIRE(readAll(file.path().string()) == "à côté\n");
        }
    }
    REQUIRE(foundCopy);

    session->stop();
    fs::remove_all(directory);
}

TEST_CASE("Deux fichiers du même nom ne se recouvrent pas", "[RemoteEditSession]") {
    // Deux `config.yml` de deux serveurs — ou de deux chemins — doivent avoir deux copies locales.
    const auto host = Uuid::random();
    const auto first = RemoteEditSession::cacheDirectory(host, "/etc/nginx/config.yml");
    const auto second = RemoteEditSession::cacheDirectory(host, "/opt/app/config.yml");
    REQUIRE(first != second);

    const auto elsewhere = RemoteEditSession::cacheDirectory(Uuid::random(), "/etc/nginx/config.yml");
    REQUIRE(first != elsewhere);
}
