#include "sftp/SFTPTransport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

using namespace termix;
namespace fs = std::filesystem;

// Suite propre à Linux, sans jumelle Swift. Elle parle à un **vrai** `sftp-server` d'OpenSSH lancé
// en local : le même protocole que derrière `ssh -s hôte sftp`, sans réseau, sans authentification
// et sans serveur à installer. C'est ce qui permet d'éprouver le réassemblage du flux et les
// opérations pour de bon, là où `SFTPWireTests` ne couvre que l'encodage des trames.

namespace {

/// Emplacements du binaire selon la distribution ; vide si aucun n'existe.
std::string sftpServerPath() {
    for (const auto* candidate : {
             "/usr/libexec/sftp-server",           // macOS, Fedora
             "/usr/lib/openssh/sftp-server",       // Debian, Ubuntu
             "/usr/lib/ssh/sftp-server",           // Arch
             "/usr/libexec/openssh/sftp-server",   // ancienne Fedora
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
    const auto path = fs::temp_directory_path() / ("termix-sftp-" + std::to_string(rd()));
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

TEST_CASE("Le transport négocie sa version à l'ouverture", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    SFTPTransport transport(server, {});
    const auto opened = waitFor<Result<void, SFTPTransport::TransportError>>(
        [&](auto done) { transport.open(done); }
    );
    REQUIRE(opened.ok());
    REQUIRE(transport.isActive());
}

TEST_CASE("Un dossier se liste, y compris au-delà d'une seule page", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    // Assez d'entrées pour que le serveur réponde en plusieurs READDIR : c'est la boucle de
    // pagination qu'on veut éprouver, pas le premier paquet.
    for (int i = 0; i < 300; ++i) {
        std::ofstream(directory / ("fichier-" + std::to_string(i) + ".txt")) << i;
    }

    SFTPTransport transport(server, {});
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) { transport.open(done); }).ok());

    const auto listed = waitFor<Result<std::vector<SFTPWire::Name>, SFTPTransport::TransportError>>(
        [&](auto done) { transport.listDirectory(directory.string(), done); }
    );
    REQUIRE(listed.ok());

    int found = 0;
    for (const auto& entry : listed.value()) {
        if (entry.filename.starts_with("fichier-")) ++found;
    }
    REQUIRE(found == 300);
    fs::remove_all(directory);
}

TEST_CASE("Un fichier s'écrit puis se relit à l'identique", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();
    const auto path = (directory / "contenu.bin").string();

    // Plus d'un morceau de 32 Kio : c'est le découpage et le réassemblage qu'on éprouve.
    QByteArray payload;
    for (int i = 0; i < 100000; ++i) payload.append(static_cast<char>(i % 251));

    SFTPTransport transport(server, {});
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) { transport.open(done); }).ok());

    const auto handle = waitFor<Result<SFTPTransport::Handle, SFTPTransport::TransportError>>([&](auto done) {
        transport.openFile(
            path, SFTPWire::OpenFlags::write | SFTPWire::OpenFlags::create | SFTPWire::OpenFlags::truncate,
            0644, done
        );
    });
    REQUIRE(handle.ok());

    for (qsizetype offset = 0; offset < payload.size(); offset += SFTPTransport::chunkSize) {
        const auto slice = payload.mid(offset, SFTPTransport::chunkSize);
        const auto written = waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) {
            transport.writeChunk(handle.value(), static_cast<std::uint64_t>(offset), slice, done);
        });
        REQUIRE(written.ok());
    }
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) {
                transport.closeHandle(handle.value(), done);
            }).ok());

    const auto attributes = waitFor<Result<SFTPWire::Attributes, SFTPTransport::TransportError>>(
        [&](auto done) { transport.attributes(path, done); }
    );
    REQUIRE(attributes.ok());
    REQUIRE(attributes.value().size == static_cast<std::uint64_t>(payload.size()));

    const auto reading = waitFor<Result<SFTPTransport::Handle, SFTPTransport::TransportError>>(
        [&](auto done) { transport.openFile(path, SFTPWire::OpenFlags::read, std::nullopt, done); }
    );
    REQUIRE(reading.ok());

    QByteArray relu;
    while (true) {
        const auto chunk = waitFor<Result<std::optional<QByteArray>, SFTPTransport::TransportError>>(
            [&](auto done) {
                transport.readChunk(reading.value(), static_cast<std::uint64_t>(relu.size()), done);
            }
        );
        REQUIRE(chunk.ok());
        if (!chunk.value()) break;
        relu.append(*chunk.value());
    }
    REQUIRE(relu == payload);

    fs::remove_all(directory);
}

TEST_CASE("Créer, renommer, supprimer", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    const auto directory = temporaryDirectory();

    SFTPTransport transport(server, {});
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) { transport.open(done); }).ok());

    const auto created = (directory / "dossier").string();
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) {
                transport.makeDirectory(created, done);
            }).ok());
    REQUIRE(fs::is_directory(created));

    const auto renamed = (directory / "renommé").string();
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) {
                transport.rename(created, renamed, done);
            }).ok());
    REQUIRE(fs::is_directory(renamed));

    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) {
                transport.remove(renamed, true, done);
            }).ok());
    REQUIRE_FALSE(fs::exists(renamed));

    fs::remove_all(directory);
}

TEST_CASE("Un fichier absent rend un statut, pas une trame illisible", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    SFTPTransport transport(server, {});
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) { transport.open(done); }).ok());

    const auto result = waitFor<Result<SFTPWire::Attributes, SFTPTransport::TransportError>>(
        [&](auto done) { transport.attributes("/termix-nexiste-pas/du-tout", done); }
    );
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error().kind == SFTPTransport::TransportError::Kind::Status);
    REQUIRE(result.error().status == SFTPWire::StatusCode::NoSuchFile);
}

TEST_CASE("Le chemin réel se résout", "[SFTPTransport]") {
    REQUIRE_SFTP_SERVER();
    SFTPTransport transport(server, {});
    REQUIRE(waitFor<Result<void, SFTPTransport::TransportError>>([&](auto done) { transport.open(done); }).ok());

    const auto resolved = waitFor<Result<std::string, SFTPTransport::TransportError>>(
        [&](auto done) { transport.realPath(".", done); }
    );
    REQUIRE(resolved.ok());
    REQUIRE(resolved.value().front() == '/');
}
