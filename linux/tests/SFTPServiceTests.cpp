#include "sftp/SFTPService.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

using namespace termix;
namespace fs = std::filesystem;

// Comme `SFTPTransportTests` : un vrai `sftp-server` local, pas de réseau, pas de serveur à
// installer. Ce qui s'éprouve ici est la couche au-dessus du fil — tri des entrées, traduction des
// erreurs, boucles de lecture et d'écriture, avancement des transferts.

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

template <typename T>
T waitFor(const std::function<void(std::function<void(T)>)>& start) {
    application();
    QEventLoop loop;
    std::optional<T> captured;
    start([&](T value) {
        captured = std::move(value);
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();
    REQUIRE(captured.has_value());
    return std::move(*captured);
}

fs::path temporaryDirectory() {
    std::random_device rd;
    const auto path = fs::temp_directory_path() / ("termix-service-" + std::to_string(rd()));
    fs::create_directories(path);
    return path;
}

}  // namespace

// `application()` d'abord : une opération SFTP lancée hors d'une attente créerait son `QProcess`
// avant que `QCoreApplication` existe, et ses notifications de lecture ne seraient jamais armées.
#define REQUIRE_SFTP_SERVER()                                                        \
    application();                                                                   \
    const auto server = sftpServerPath();                                            \
    if (server.empty()) SKIP("sftp-server introuvable sur cette machine");

TEST_CASE("Le listage range les dossiers d'abord, puis dans l'ordre naturel", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    fs::create_directory(directory / "zeta");
    fs::create_directory(directory / "alpha");
    std::ofstream(directory / "srv10.txt") << "x";
    std::ofstream(directory / "srv2.txt") << "x";
    std::ofstream(directory / ".caché") << "x";

    SFTPService service("test", server, {});
    const auto listed = waitFor<Result<std::vector<SFTPService::Entry>, SFTPService::ServiceError>>(
        [&](auto done) { service.listDirectory(directory.string(), done); }
    );
    REQUIRE(listed.ok());

    std::vector<std::string> names;
    for (const auto& entry : listed.value()) names.push_back(entry.name);
    // Les dossiers d'abord ; « .caché » est un fichier et se range donc avec eux, pas en tête.
    REQUIRE(names == std::vector<std::string>{"alpha", "zeta", ".caché", "srv2.txt", "srv10.txt"});

    REQUIRE(listed.value()[0].isDirectory());
    REQUIRE_FALSE(listed.value()[2].isDirectory());
    REQUIRE(listed.value()[2].isHidden());
    fs::remove_all(directory);
}

TEST_CASE("Un contenu écrit se relit à l'identique", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto path = (directory / "note.txt").string();

    // Au-delà d'un morceau de 32 Kio : c'est la boucle qu'on éprouve, pas un aller-retour unique.
    QByteArray payload;
    for (int i = 0; i < 90000; ++i) payload.append(static_cast<char>('a' + (i % 26)));

    SFTPService service("test", server, {});
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.write(payload, path, done);
            }).ok());

    const auto reread = waitFor<Result<QByteArray, SFTPService::ServiceError>>(
        [&](auto done) { service.read(path, done); }
    );
    REQUIRE(reread.ok());
    REQUIRE(reread.value() == payload);
    fs::remove_all(directory);
}

TEST_CASE("Un transfert rend son avancement, et finit à 1", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto source = (directory / "source.bin").string();
    const auto remote = (directory / "distant.bin").string();
    const auto back = (directory / "retour.bin").string();

    {
        std::ofstream file(source, std::ios::binary);
        for (int i = 0; i < 80000; ++i) file.put(static_cast<char>(i % 256));
    }

    SFTPService service("test", server, {});

    std::vector<double> steps;
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.upload(source, remote, [&steps](double value) { steps.push_back(value); }, done);
            }).ok());
    REQUIRE(steps.size() > 1);
    REQUIRE(steps.back() == 1.0);
    REQUIRE(std::ranges::is_sorted(steps));

    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.download(remote, back, nullptr, done);
            }).ok());
    REQUIRE(fs::file_size(back) == fs::file_size(source));
    fs::remove_all(directory);
}

TEST_CASE("Un téléchargement qui échoue ne laisse pas de fichier à moitié reçu", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto local = (directory / "jamais-recu.bin").string();

    SFTPService service("test", server, {});
    const auto result = waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
        service.download("/termix-nexiste-pas/du-tout", local, nullptr, done);
    });
    REQUIRE_FALSE(result.ok());
    REQUIRE_FALSE(fs::exists(local));
    fs::remove_all(directory);
}

TEST_CASE("Créer, renommer, changer les droits, supprimer", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    SFTPService service("test", server, {});

    const auto created = (directory / "dossier").string();
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.createDirectory(created, done);
            }).ok());

    const auto file = (directory / "fichier.txt").string();
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.write(QByteArray("contenu"), file, done);
            }).ok());

    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.setPermissions(0600, file, done);
            }).ok());
    REQUIRE((fs::status(file).permissions() & fs::perms::owner_all) ==
            (fs::perms::owner_read | fs::perms::owner_write));

    const auto renamed = (directory / "renommé.txt").string();
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.rename(file, renamed, done);
            }).ok());

    const auto found = waitFor<Result<SFTPService::Entry, SFTPService::ServiceError>>(
        [&](auto done) { service.attributes(renamed, done); }
    );
    REQUIRE(found.ok());
    REQUIRE(found.value().name == "renommé.txt");
    REQUIRE(found.value().size == 7);

    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.remove(found.value(), done);
            }).ok());
    REQUIRE_FALSE(fs::exists(renamed));
    fs::remove_all(directory);
}

TEST_CASE("Un dossier s'envoie avec son contenu, sous-dossiers compris", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto source = root / "source";
    fs::create_directories(source / "sous" / "profond");
    std::ofstream(source / "a.txt") << "un";
    std::ofstream(source / "sous" / "b.txt") << "deux";
    std::ofstream(source / "sous" / "profond" / "c.txt") << "trois";

    const auto target = (root / "cible").string();
    SFTPService service("test", server, {});

    std::vector<double> steps;
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.uploadDirectory(
                    source.string(), target, [&steps](double value) { steps.push_back(value); }, done
                );
            }).ok());

    REQUIRE(fs::exists(target + "/a.txt"));
    REQUIRE(fs::exists(target + "/sous/b.txt"));
    REQUIRE(fs::exists(target + "/sous/profond/c.txt"));
    REQUIRE(fs::file_size(target + "/sous/profond/c.txt") == 5);
    REQUIRE(steps.back() == 1.0);
    fs::remove_all(root);
}

TEST_CASE("Un dossier se reçoit avec son contenu", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto remote = root / "distant";
    fs::create_directories(remote / "sous");
    std::ofstream(remote / "a.txt") << "un";
    std::ofstream(remote / "sous" / "b.txt") << "deux";

    const auto local = (root / "local").string();
    SFTPService service("test", server, {});

    std::vector<double> steps;
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.downloadDirectory(
                    remote.string(), local, [&steps](double value) { steps.push_back(value); }, done
                );
            }).ok());

    REQUIRE(fs::exists(local + "/a.txt"));
    REQUIRE(fs::exists(local + "/sous/b.txt"));
    REQUIRE(fs::file_size(local + "/sous/b.txt") == 4);
    REQUIRE(steps.back() == 1.0);
    fs::remove_all(root);
}

TEST_CASE("Un dossier vide se reçoit quand même, sans avancement à rebours", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto remote = root / "vide";
    fs::create_directories(remote);
    const auto local = (root / "recu").string();

    SFTPService service("test", server, {});
    std::vector<double> steps;
    REQUIRE(waitFor<Result<void, SFTPService::ServiceError>>([&](auto done) {
                service.downloadDirectory(
                    remote.string(), local, [&steps](double value) { steps.push_back(value); }, done
                );
            }).ok());

    REQUIRE(fs::is_directory(local));
    REQUIRE(steps == std::vector<double>{1.0});
    fs::remove_all(root);
}

TEST_CASE("Une erreur du serveur devient un message présentable", "[SFTPService]") {
    REQUIRE_SFTP_SERVER();
    SFTPService service("web-01", server, {});
    const auto result = waitFor<Result<SFTPService::Entry, SFTPService::ServiceError>>(
        [&](auto done) { service.attributes("/termix-nexiste-pas/du-tout", done); }
    );
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error().kind == SFTPService::ServiceError::Kind::Operation);
    REQUIRE_FALSE(result.error().message().empty());
}
