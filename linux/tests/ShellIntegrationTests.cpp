#include "ssh/ShellIntegration.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace termix;
namespace fs = std::filesystem;

namespace {

struct ShellRun {
    int status;
    std::string output;
};

/// Lance `/bin/sh -c script`, lui passe `input` sur l'entrée standard, et rend ce qu'il a écrit sur
/// la sortie standard. Équivalent du `Process` que la suite Swift emploie pour la même raison :
/// compter les apostrophes ne prouve rien, seule la restitution par un vrai shell fait foi.
ShellRun runShell(const std::string& script, const std::string& input = "") {
    int inPipe[2];
    int outPipe[2];
    if (pipe(inPipe) != 0 || pipe(outPipe) != 0) throw std::runtime_error("pipe() a échoué");

    const pid_t pid = fork();
    if (pid < 0) throw std::runtime_error("fork() a échoué");

    if (pid == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        const int devNull = open("/dev/null", O_WRONLY);
        if (devNull >= 0) dup2(devNull, STDERR_FILENO);
        close(inPipe[0]);
        close(inPipe[1]);
        close(outPipe[0]);
        close(outPipe[1]);
        execl("/bin/sh", "sh", "-c", script.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }

    close(inPipe[0]);
    close(outPipe[1]);
    if (!input.empty()) {
        [[maybe_unused]] const auto written = ::write(inPipe[1], input.data(), input.size());
    }
    close(inPipe[1]);

    std::string output;
    char buffer[4096];
    ssize_t n;
    while ((n = ::read(outPipe[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(n));
    }
    close(outPipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return ShellRun{code, output};
}

std::string shellInterpretation(const std::string& quoted) {
    return runShell("printf '%s' " + quoted).output;
}

fs::path makeTempDirectory() {
    auto pattern = fs::temp_directory_path() / "termix-shell-XXXXXX";
    std::string templateStr = pattern.string();
    if (mkdtemp(templateStr.data()) == nullptr) throw std::runtime_error("mkdtemp() a échoué");
    return fs::path(templateStr);
}

int permissionsOf(const fs::path& path) {
    struct stat info{};
    if (stat(path.c_str(), &info) != 0) throw std::runtime_error("stat() a échoué");
    return static_cast<int>(info.st_mode & 0777);
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

/// Joue la commande d'écriture atomique dans un vrai shell, contenu passé par l'entrée standard.
int writeAtomically(const std::string& content, const fs::path& path) {
    return runShell(ShellIntegration::atomicWriteCommand(path.string()), content).status;
}

}  // namespace

// MARK: - Citation

TEST_CASE("Une valeur ordinaire est simplement encadrée", "[ShellIntegration]") {
    REQUIRE(ShellIntegration::singleQuoted("/var/www") == "'/var/www'");
}

TEST_CASE("Espaces et caractères spéciaux du shell sont neutralisés", "[ShellIntegration]") {
    const auto path = GENERATE(as<std::string>{},
        "/tmp/mon dossier", "/tmp/a;rm -rf /", "/tmp/$(id)", "/tmp/`id`", "/tmp/a&b", "/tmp/a|b",
        "/tmp/a>b", "/tmp/*");
    CAPTURE(path);
    const auto quoted = ShellIntegration::singleQuoted(path);
    // Entre apostrophes simples, le shell POSIX n'interprète strictement rien.
    REQUIRE(quoted == "'" + path + "'");
    REQUIRE(quoted.front() == '\'');
    REQUIRE(quoted.back() == '\'');
}

TEST_CASE("Une apostrophe dans le chemin ne casse pas la citation", "[ShellIntegration]") {
    // Le seul caractère dangereux : il faut fermer, échapper, rouvrir. Sans ça,
    // « /tmp/l'été;rm -rf / » sortirait de la citation et exécuterait la suite.
    REQUIRE(ShellIntegration::singleQuoted("/tmp/l'été") == "'/tmp/l'\\''été'");
}

TEST_CASE("Un vrai shell restitue le chemin à l'identique", "[ShellIntegration]") {
    // Le test qui compte : ce que /bin/sh comprend doit être exactement ce qu'on lui a donné. Si
    // une évasion réussissait, la sortie différerait — ou la commande injectée s'exécuterait.
    const auto path = GENERATE(as<std::string>{},
        "/var/www", "/tmp/mon dossier", "/tmp/l'été", "/tmp/a;rm -rf /", "/tmp/$(id)", "/tmp/`id`",
        "/tmp/x'; rm -rf / #", "/tmp/'''", "/tmp/a\"b", "/tmp/*", "/tmp/${HOME}", "");
    CAPTURE(path);
    const auto interpreted = shellInterpretation(ShellIntegration::singleQuoted(path));
    REQUIRE(interpreted == path);
}

TEST_CASE("Une injection ne laisse aucune trace d'exécution", "[ShellIntegration]") {
    const auto directory = makeTempDirectory();
    const auto marker = directory / "temoin";

    // Un chemin qui, mal cité, créerait le fichier témoin.
    const std::string attack = "/tmp/x'; touch " + marker.string() + " #";
    runShell("printf '%s' " + ShellIntegration::singleQuoted(attack));

    REQUIRE_FALSE(fs::exists(marker));
    fs::remove_all(directory);
}

// MARK: - Commande de reprise

TEST_CASE("La commande de reprise se place puis rend la main au shell", "[ShellIntegration]") {
    const auto command = ShellIntegration::resumeCommand("/var/www");
    REQUIRE(command.starts_with("cd -- '/var/www'"));
    REQUIRE(command.find("exec") != std::string::npos);
    // Sans repli, un hôte sans SHELL défini se retrouverait sans shell du tout.
    REQUIRE(command.find("${SHELL:-/bin/sh}") != std::string::npos);
}

TEST_CASE("Le répertoire de reprise est cité dans la commande distante", "[ShellIntegration]") {
    const auto command = ShellIntegration::resumeCommand("/tmp/a;rm -rf /");
    REQUIRE(command.starts_with("cd -- '/tmp/a;rm -rf /'"));
}

// MARK: - Écriture atomique

TEST_CASE("Un fichier neuf est créé, fermé aux autres", "[ShellIntegration]") {
    const auto directory = makeTempDirectory();
    const auto file = directory / "notes.txt";

    REQUIRE(writeAtomically("bonjour\n", file) == 0);
    REQUIRE(readFile(file) == "bonjour\n");
    REQUIRE((permissionsOf(file) & 0077) == 0);

    fs::remove_all(directory);
}

TEST_CASE("Les droits d'un fichier existant sont préservés", "[ShellIntegration]") {
    // Le cas qui motive tout ça : un /etc/cron.d/… réécrit en 0600 serait silencieusement ignoré
    // par cron, sans un message nulle part.
    const auto directory = makeTempDirectory();
    const auto file = directory / "certbot";

    {
        std::ofstream out(file, std::ios::binary);
        out << "avant\n";
    }
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read |
                              fs::perms::others_read);

    REQUIRE(writeAtomically("après\n", file) == 0);
    REQUIRE(readFile(file) == "après\n");
    REQUIRE(permissionsOf(file) == 0644);

    fs::remove_all(directory);
}

TEST_CASE("Aucun temporaire ne reste derrière", "[ShellIntegration]") {
    const auto directory = makeTempDirectory();
    const auto file = directory / "crontab";

    writeAtomically("* * * * * true\n", file);

    std::size_t count = 0;
    std::string onlyEntry;
    for (const auto& entry : fs::directory_iterator(directory)) {
        ++count;
        onlyEntry = entry.path().filename().string();
    }
    REQUIRE(count == 1);
    REQUIRE(onlyEntry == "crontab");

    fs::remove_all(directory);
}

TEST_CASE("Un chemin biscornu passe sans être interprété", "[ShellIntegration]") {
    const auto name = GENERATE(as<std::string>{}, "mon fichier", "l'été", "a;rm -rf .", "$(id)", "a b'c\"d");
    CAPTURE(name);
    const auto directory = makeTempDirectory();
    const auto file = directory / name;

    REQUIRE(writeAtomically("contenu\n", file) == 0);
    REQUIRE(readFile(file) == "contenu\n");

    fs::remove_all(directory);
}

TEST_CASE("Un échec laisse la cible intacte plutôt que tronquée", "[ShellIntegration]") {
    // C'est la raison d'être du temporaire : un `cat > fichier` tronque dès l'ouverture, et une
    // coupure au milieu du transfert laisserait une crontab amputée que le démon lira dans la
    // minute.
    const auto directory = makeTempDirectory();
    const auto file = directory / "crontab";
    {
        std::ofstream out(file, std::ios::binary);
        out << "avant\n";
    }

    // Dossier en lecture seule : le temporaire ne peut pas être créé.
    fs::permissions(directory, fs::perms::owner_read | fs::perms::owner_exec);

    REQUIRE(writeAtomically("après\n", file) != 0);
    fs::permissions(directory, fs::perms::owner_all);
    REQUIRE(readFile(file) == "avant\n");

    fs::remove_all(directory);
}

// MARK: - Snippet

TEST_CASE("Le snippet est encadré par ses marqueurs", "[ShellIntegration]") {
    REQUIRE(ShellIntegration::snippet.starts_with(ShellIntegration::beginMarker));
    REQUIRE(ShellIntegration::snippet.ends_with(ShellIntegration::endMarker));
}

TEST_CASE("Le snippet couvre zsh et bash", "[ShellIntegration]") {
    REQUIRE(ShellIntegration::snippet.find("ZSH_VERSION") != std::string::npos);
    REQUIRE(ShellIntegration::snippet.find("BASH_VERSION") != std::string::npos);
    REQUIRE(ShellIntegration::snippet.find("add-zsh-hook") != std::string::npos);
    REQUIRE(ShellIntegration::snippet.find("PROMPT_COMMAND") != std::string::npos);
}

TEST_CASE("Le snippet émet bien un OSC 7 et pourcent-encode le chemin", "[ShellIntegration]") {
    REQUIRE(ShellIntegration::snippet.find("]7;file://") != std::string::npos);
    // Sans encodage, un répertoire à espace ou à accent produirait une URL que notre propre
    // Osc7Parser rejetterait — à raison.
    REQUIRE(ShellIntegration::snippet.find("%%%02X") != std::string::npos);
}

TEST_CASE("Le snippet ne s'exécute pas hors terminal", "[ShellIntegration]") {
    // Sans ce garde-fou, un `ssh hôte commande` non interactif verrait la séquence polluer sa
    // sortie standard.
    REQUIRE(ShellIntegration::snippet.find("[ -t 1 ] || return") != std::string::npos);
}

TEST_CASE("La commande d'installation sauvegarde avant d'écrire", "[ShellIntegration]") {
    const auto command = ShellIntegration::installCommand({"~/.zshrc"});
    REQUIRE(command.find("cp \"$f\" \"$f.termix-backup\"") != std::string::npos);
}

TEST_CASE("Réinstaller remplace le bloc au lieu de l'empiler", "[ShellIntegration]") {
    const auto command = ShellIntegration::installCommand({"~/.zshrc"});
    // Le `sed` supprime l'ancien bloc entre marqueurs avant que le nouveau soit ajouté.
    REQUIRE(command.find("sed -i.bak") != std::string::npos);
    REQUIRE(command.find("termix osc7") != std::string::npos);
}

TEST_CASE("La commande d'installation ignore un fichier absent", "[ShellIntegration]") {
    REQUIRE(ShellIntegration::installCommand().find("[ -e \"$f\" ] || continue") != std::string::npos);
}
