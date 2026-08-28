#include "sftp/FileBrowserModel.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <filesystem>
#include <fstream>
#include <random>

using namespace termix;
namespace fs = std::filesystem;

// Suite propre à Linux, contre un vrai `sftp-server`. Le modèle est la moitié du navigateur de
// fichiers qui se teste : navigation, retour en arrière sur un dossier illisible, transferts d'un
// volet à l'autre.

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

/// Fait tourner la boucle jusqu'à ce que `ready` réponde vrai, ou jusqu'au délai de garde.
void pumpUntil(const std::function<bool()>& ready, int timeoutMs = 15000) {
    application();
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (ready()) loop.quit();
    });
    poll.start(20);
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    if (!ready()) loop.exec();
    REQUIRE(ready());
}

fs::path temporaryDirectory() {
    std::random_device rd;
    const auto path = fs::temp_directory_path() / ("termix-browser-" + std::to_string(rd()));
    fs::create_directories(path);
    return path;
}

TermixHost testHost() {
    TermixHost host;
    host.name = "test";
    host.hostName = "localhost";
    return host;
}

}  // namespace

// `application()` d'abord, et ce n'est pas une formalité : ces tests lancent une opération SFTP —
// donc un `QProcess` — **avant** d'entrer dans `pumpUntil`. Sans instance de `QCoreApplication`,
// le processus démarre mais ses notifications de lecture ne sont jamais armées, et le rappel
// n'arrive jamais. Seul le premier test du binaire en souffrait, ce qui rendait le symptôme
// déroutant.
#define REQUIRE_SFTP_SERVER()                                                        \
    application();                                                                   \
    const auto server = sftpServerPath();                                            \
    if (server.empty()) SKIP("sftp-server introuvable sur cette machine");

TEST_CASE("Le volet distant se peuple et suit la navigation", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    fs::create_directories(root / "dossier");
    std::ofstream(root / "dossier" / "dedans.txt") << "x";
    std::ofstream(root / "a.txt") << "x";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);

    model.navigateRemote(root.string());
    pumpUntil([&] { return !model.isLoading() && model.remoteEntries().size() == 2; });
    REQUIRE(model.remoteEntries().front().name == "dossier");

    model.openRemote(model.remoteEntries().front());
    pumpUntil([&] { return model.remotePath() == (root / "dossier").string(); });
    pumpUntil([&] { return !model.isLoading() && model.remoteEntries().size() == 1; });
    REQUIRE(model.remoteEntries().front().name == "dedans.txt");

    model.remoteParent();
    pumpUntil([&] { return model.remotePath() == root.string() && model.remoteEntries().size() == 2; });

    fs::remove_all(root);
}

TEST_CASE("Un dossier illisible ramène au précédent au lieu de vider le volet", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    std::ofstream(root / "a.txt") << "x";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);

    model.navigateRemote(root.string());
    pumpUntil([&] { return !model.isLoading() && !model.remoteEntries().empty(); });

    model.navigateRemote("/termix-nexiste-pas");
    pumpUntil([&] { return model.lastError().has_value(); });

    REQUIRE(model.remotePath() == root.string());
    REQUIRE(model.remoteEntries().size() == 1);

    fs::remove_all(root);
}

TEST_CASE("Les fichiers cachés n'apparaissent que si on le demande", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    std::ofstream(root / "visible.txt") << "x";
    std::ofstream(root / ".caché") << "x";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);

    model.navigateRemote(root.string());
    pumpUntil([&] { return !model.isLoading() && !model.remoteEntries().empty(); });
    REQUIRE(model.remoteEntries().size() == 1);

    model.setShowsHiddenFiles(true);
    pumpUntil([&] { return !model.isLoading() && model.remoteEntries().size() == 2; });

    fs::remove_all(root);
}

TEST_CASE("Créer, renommer et supprimer un dossier distant", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);
    model.navigateRemote(root.string());
    pumpUntil([&] { return !model.isLoading(); });

    model.createRemoteDirectory("neuf");
    pumpUntil([&] { return model.remoteEntries().size() == 1; });
    REQUIRE(fs::is_directory(root / "neuf"));

    model.renameRemote(model.remoteEntries().front(), "renommé");
    pumpUntil([&] { return fs::is_directory(root / "renommé"); });

    model.removeRemote(model.remoteEntries().front());
    pumpUntil([&] { return model.remoteEntries().empty(); });
    REQUIRE_FALSE(fs::exists(root / "renommé"));

    fs::remove_all(root);
}

TEST_CASE("Un envoi passe par la file et rafraîchit les deux volets", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto local = root / "local";
    const auto remote = root / "distant";
    fs::create_directories(local);
    fs::create_directories(remote);
    std::ofstream(local / "envoi.txt") << "contenu";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);
    model.setLocalPath(local.string());
    model.navigateRemote(remote.string());
    pumpUntil([&] { return !model.isLoading(); });

    REQUIRE(model.localEntries().size() == 1);
    model.upload(model.localEntries().front());

    REQUIRE(model.transfers().transfers().size() == 1);
    pumpUntil([&] { return !model.transfers().hasActivity(); });
    REQUIRE(model.transfers().transfers().front().state == TransferQueue::State::Finished);

    // Le volet distant se relit tout seul une fois la file vidée.
    pumpUntil([&] { return model.remoteEntries().size() == 1; });
    REQUIRE(fs::exists(remote / "envoi.txt"));

    fs::remove_all(root);
}

TEST_CASE("Un dépôt de chemins envoie fichiers et dossiers", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto remote = root / "distant";
    fs::create_directories(remote);
    fs::create_directories(root / "arbre" / "sous");
    std::ofstream(root / "arbre" / "sous" / "feuille.txt") << "f";
    std::ofstream(root / "seul.txt") << "s";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);
    model.navigateRemote(remote.string());
    pumpUntil([&] { return !model.isLoading(); });

    model.uploadPaths({(root / "arbre").string(), (root / "seul.txt").string(),
                       (root / "inexistant").string()});

    // Le chemin qui n'existe pas est ignoré, pas mis en file : deux transferts, pas trois.
    REQUIRE(model.transfers().transfers().size() == 2);
    pumpUntil([&] { return !model.transfers().hasActivity(); }, 30000);

    REQUIRE(fs::exists(remote / "seul.txt"));
    REQUIRE(fs::exists(remote / "arbre" / "sous" / "feuille.txt"));

    fs::remove_all(root);
}

TEST_CASE("Une réception dépose dans le dossier local affiché", "[FileBrowserModel]") {
    REQUIRE_SFTP_SERVER();
    const auto root = temporaryDirectory();
    const auto local = root / "local";
    const auto remote = root / "distant";
    fs::create_directories(local);
    fs::create_directories(remote);
    std::ofstream(remote / "recu.txt") << "depuis le serveur";

    SFTPService service("test", server, {});
    FileBrowserModel model(testHost(), &service);
    model.setLocalPath(local.string());
    model.navigateRemote(remote.string());
    pumpUntil([&] { return !model.isLoading() && !model.remoteEntries().empty(); });

    model.download(model.remoteEntries().front());
    pumpUntil([&] { return !model.transfers().hasActivity(); });

    REQUIRE(fs::exists(local / "recu.txt"));
    REQUIRE(fs::file_size(local / "recu.txt") == 17);

    fs::remove_all(root);
}
