#include "ssh/ControlSocket.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace termix;
namespace fs = std::filesystem;

namespace {

/// Faux dossier personnel, volontairement **court** : un chemin de test à rallonge ferait basculer
/// le choix sur le repli et ne testerait plus rien.
std::string temporaryHome() {
    std::random_device rd;
    const std::string path = "/tmp/tx-" + std::to_string(rd() % 100000000);
    fs::create_directories(path);
    return path;
}

mode_t modeOf(const std::string& path) {
    struct stat info{};
    if (::lstat(path.c_str(), &info) != 0) return 0;
    return info.st_mode & 07777;
}

}  // namespace

// MARK: - Choix de l'emplacement

TEST_CASE("Le dossier personnel est préféré", "[ControlSocket]") {
    const auto chosen = ControlSocket::candidate("/home/arthur", 1000);
    REQUIRE(chosen.ok());
    REQUIRE(chosen.value().directory() == "/home/arthur/.termix/cm");
    REQUIRE(chosen.value().socketPath() == "/home/arthur/.termix/cm/%C");
}

TEST_CASE("Un chemin personnel trop long bascule sur /tmp", "[ControlSocket]") {
    // Un nom d'utilisateur à rallonge suffit à faire dépasser `sun_path` : c'est exactement le cas
    // qu'on ne veut pas découvrir à l'exécution, avec un `ssh` refusant de créer le socket.
    const std::string home = "/home/jean-baptiste.de-la-tour-du-pin-tres-tres-long";
    const auto chosen = ControlSocket::candidate(home, 1000);
    REQUIRE(chosen.ok());
    REQUIRE(chosen.value().directory() == "/tmp/.termix-1000/cm");
}

TEST_CASE("Tout emplacement retenu tient dans sun_path", "[ControlSocket]") {
    std::string longHome;
    for (int i = 0; i < 60; ++i) longHome += "/x";

    const auto home = GENERATE_COPY(std::string("/home/a"), std::string("/home/arthur"), longHome);
    const auto chosen = ControlSocket::candidate(home, 1000);
    REQUIRE(chosen.ok());
    REQUIRE(chosen.value().fits());
    REQUIRE(chosen.value().expandedLength() <= ControlSocket::maximumPathLength);
}

TEST_CASE("La longueur compte %C développé, pas les deux caractères du jeton", "[ControlSocket]") {
    const ControlSocket::Candidate candidate{"/tmp", {"a"}};
    REQUIRE(candidate.expandedLength() == std::string("/tmp/a").size() + 1 + ControlSocket::tokenLength);
}

TEST_CASE("Le repli /tmp isole par uid", "[ControlSocket]") {
    const auto all = ControlSocket::candidates("/home/arthur", 42);
    REQUIRE_FALSE(all.empty());
    REQUIRE(all.back().directory() == "/tmp/.termix-42/cm");
}

// MARK: - Mise en place

TEST_CASE("Le dossier est créé en 0700", "[ControlSocket]") {
    const auto home = temporaryHome();
    const auto path = ControlSocket::prepared(home, ::getuid());
    REQUIRE(path.ok());
    REQUIRE(path.value() == home + "/.termix/cm/%C");
    REQUIRE(modeOf(home + "/.termix") == 0700);
    REQUIRE(modeOf(home + "/.termix/cm") == 0700);
    fs::remove_all(home);
}

TEST_CASE("Rejouable sans dommage", "[ControlSocket]") {
    const auto home = temporaryHome();
    const auto first = ControlSocket::prepared(home, ::getuid());
    const auto second = ControlSocket::prepared(home, ::getuid());
    REQUIRE(first.ok());
    REQUIRE(second.ok());
    REQUIRE(first.value() == second.value());
    fs::remove_all(home);
}

TEST_CASE("Un dossier devenu lisible par les autres est refermé", "[ControlSocket]") {
    // Le cas qui compte : quiconque atteint ce socket ouvre une session sur l'hôte sans
    // authentification. Un dossier ouvert entre deux lancements doit être refermé, pas subi.
    const auto home = temporaryHome();
    REQUIRE(ControlSocket::prepared(home, ::getuid()).ok());
    REQUIRE(::chmod((home + "/.termix/cm").c_str(), 0755) == 0);

    REQUIRE(ControlSocket::prepared(home, ::getuid()).ok());
    REQUIRE(modeOf(home + "/.termix/cm") == 0700);
    fs::remove_all(home);
}

TEST_CASE("Un fichier à la place du dossier est signalé, pas contourné", "[ControlSocket]") {
    const auto home = temporaryHome();
    { std::ofstream(home + "/.termix"); }

    const auto result = ControlSocket::prepared(home, ::getuid());
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ControlSocket::SocketError::notADirectory(home + "/.termix"));
    fs::remove_all(home);
}

TEST_CASE("Un dossier appartenant à quelqu'un d'autre est refusé", "[ControlSocket]") {
    const auto home = temporaryHome();
    REQUIRE(ControlSocket::prepared(home, ::getuid()).ok());

    // On ne peut pas donner un dossier à un autre utilisateur sans être root ; on inverse donc le
    // test en prétendant être quelqu'un d'autre. Le dossier existant n'est alors plus « à nous »,
    // et c'est précisément ce que la vérification doit voir.
    const auto result = ControlSocket::prepared(home, ::getuid() + 1);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ControlSocket::SocketError::foreignOwner(home + "/.termix"));
    fs::remove_all(home);
}
