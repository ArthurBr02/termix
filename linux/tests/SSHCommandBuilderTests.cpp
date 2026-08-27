#include "ssh/SSHCommandBuilder.hpp"
#include "ssh/ShellIntegration.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace termix;

namespace {

using Args = std::vector<std::string>;

TermixHost makeHost(
    std::string name,
    std::string hostName,
    std::optional<std::string> user = std::nullopt,
    std::optional<int> port = std::nullopt,
    std::optional<std::string> identityFile = std::nullopt,
    std::optional<Uuid> proxyJumpID = std::nullopt,
    std::vector<std::string> extraOptions = {}
) {
    TermixHost host;
    host.name = std::move(name);
    host.hostName = std::move(hostName);
    host.user = std::move(user);
    host.port = port;
    host.identityFile = std::move(identityFile);
    host.proxyJumpID = proxyJumpID;
    host.extraOptions = std::move(extraOptions);
    return host;
}

Result<Args, SSHCommandBuilder::BuildError> build(const TermixHost& host, const std::vector<TermixHost>& others = {}) {
    std::map<Uuid, TermixHost> index;
    for (const auto& other : others) index.emplace(other.id, other);
    return SSHCommandBuilder::arguments(host, [index](const Uuid& id) -> std::optional<TermixHost> {
        const auto it = index.find(id);
        if (it == index.end()) return std::nullopt;
        return it->second;
    });
}

}  // namespace

// MARK: - Cas nominaux

TEST_CASE("Le minimum : un pseudo-terminal et une destination", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1");
    const auto result = build(host);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Args{"-tt", "-o", "ForwardAgent=yes", "--", "10.0.0.1"});
}

TEST_CASE("Utilisateur collé à l'adresse", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1", "deploy");
    const auto result = build(host);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Args{"-tt", "-o", "ForwardAgent=yes", "--", "deploy@10.0.0.1"});
}

TEST_CASE("Fiche complète", "[SSHCommandBuilder]") {
    const auto host = makeHost(
        "Web", "web.example.net", "deploy", 2222, "/keys/id_ed25519", std::nullopt,
        {"ServerAliveInterval=30", "StrictHostKeyChecking=yes"}
    );
    const auto result = build(host);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Args{
        "-tt", "-p", "2222", "-i", "/keys/id_ed25519",
        "-o", "ServerAliveInterval=30", "-o", "StrictHostKeyChecking=yes",
        "-o", "ForwardAgent=yes",
        "--", "deploy@web.example.net",
    });
}

TEST_CASE("Le port 22 n'est pas écrit : c'est déjà celui de ssh", "[SSHCommandBuilder]") {
    auto host = makeHost("Web", "10.0.0.1");
    host.port = std::nullopt;
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "-p") == args.end());
}

TEST_CASE("Le tilde de la clé est développé — ssh ne le fait pas lui-même", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, "~/.ssh/id_ed25519");
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    const auto it = std::find_if(args.rbegin(), args.rend(), [](const std::string& s) {
        return s.find("id_ed25519") != std::string::npos;
    });
    REQUIRE(it != args.rend());
    REQUIRE(it->front() == '/');
    REQUIRE(it->find('~') == std::string::npos);
}

// MARK: - Rebonds

TEST_CASE("Rebond simple", "[SSHCommandBuilder]") {
    const auto bastion = makeHost("Bastion", "bastion.example.net", "arthur");
    const auto web = makeHost("Web", "10.0.0.1", "deploy", std::nullopt, std::nullopt, bastion.id);
    const auto result = build(web, {bastion});
    REQUIRE(result.ok());
    REQUIRE(result.value() == Args{
        "-tt", "-J", "arthur@bastion.example.net", "-o", "ForwardAgent=yes", "--", "deploy@10.0.0.1",
    });
}

TEST_CASE("Le port du rebond est collé au format hôte:port", "[SSHCommandBuilder]") {
    const auto bastion = makeHost("Bastion", "b.example.net", "a", 2222);
    const auto web = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, bastion.id);
    const auto result = build(web, {bastion});
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "a@b.example.net:2222") != args.end());
}

TEST_CASE("Chaîne de rebonds, dans l'ordre de traversée", "[SSHCommandBuilder]") {
    const auto outer = makeHost("Externe", "outer.example.net");
    const auto inner = makeHost("Interne", "inner.local", std::nullopt, std::nullopt, std::nullopt, outer.id);
    const auto web = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, inner.id);

    const auto result = build(web, {outer, inner});
    REQUIRE(result.ok());
    const auto& args = result.value();
    const auto jumpIndex = std::find(args.begin(), args.end(), "-J");
    REQUIRE(jumpIndex != args.end());
    REQUIRE(*(jumpIndex + 1) == "inner.local,outer.example.net");
}

TEST_CASE("Un rebond qui tourne en rond est refusé", "[SSHCommandBuilder]") {
    auto first = makeHost("Un", "un.example.net");
    auto second = makeHost("Deux", "deux.example.net");
    first.proxyJumpID = second.id;
    second.proxyJumpID = first.id;

    const auto result = build(first, {first, second});
    REQUIRE_FALSE(result.ok());
}

TEST_CASE("Un rebond supprimé entre-temps est signalé", "[SSHCommandBuilder]") {
    const auto web = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, Uuid::random());
    const auto result = build(web);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == SSHCommandBuilder::BuildError::unknownProxyJump());
}

// MARK: - Injection d'argument

TEST_CASE("Le `--` ferme l'analyse d'options avant la destination", "[SSHCommandBuilder]") {
    const auto result = build(makeHost("Web", "10.0.0.1"));
    REQUIRE(result.ok());
    const auto& args = result.value();
    const auto dash = std::find(args.begin(), args.end(), "--");
    REQUIRE(dash != args.end());
    REQUIRE(std::distance(dash, args.end()) == 2);
}

TEST_CASE("Une adresse commençant par un tiret est refusée", "[SSHCommandBuilder]") {
    // Sans ça, `ssh` lirait la destination comme une option : le scénario d'attaque est
    // exactement celui-là, un ProxyCommand glissé dans un champ de la fiche.
    const auto host = makeHost("Piège", "-oProxyCommand=touch /tmp/pwned");
    REQUIRE_FALSE(build(host).ok());
}

TEST_CASE("Un utilisateur commençant par un tiret est refusé", "[SSHCommandBuilder]") {
    const auto host = makeHost("Piège", "10.0.0.1", "-oProxyCommand=id");
    REQUIRE_FALSE(build(host).ok());
}

TEST_CASE("Espaces et caractères de contrôle refusés dans l'adresse", "[SSHCommandBuilder]") {
    const auto character = GENERATE(as<std::string>{}, " ", "\t", "\n", "\r", std::string(1, '\0'));
    const auto host = makeHost("Piège", "10.0.0.1" + character + "suite");
    REQUIRE_FALSE(build(host).ok());
}

TEST_CASE("Une option avancée à espaces est acceptée : ProxyCommand en a besoin", "[SSHCommandBuilder]") {
    // `-o` consomme son argument entier, il n'y a ni shell ni redécoupage. Refuser les espaces ici
    // rendrait inutilisables les hôtes derrière un ProxyCommand — OrbStack, par exemple.
    const auto host = makeHost(
        "Orb", "127.0.0.1", std::nullopt, std::nullopt, std::nullopt, std::nullopt,
        {"ProxyCommand=/Applications/Mon App.app/helper ssh-proxy 501"}
    );
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "ProxyCommand=/Applications/Mon App.app/helper ssh-proxy 501") !=
            args.end());
}

TEST_CASE("Un chemin de clé à espaces est accepté", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, "/keys/ma clé");
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "/keys/ma clé") != args.end());
}

TEST_CASE("Une adresse vide est refusée", "[SSHCommandBuilder]") {
    const auto result = build(makeHost("Vide", "   "));
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == SSHCommandBuilder::BuildError::emptyHostName());
}

TEST_CASE("Port hors bornes refusé", "[SSHCommandBuilder]") {
    const auto port = GENERATE(0, -1, 65536, 100000);
    auto host = makeHost("Web", "10.0.0.1");
    host.port = port;
    const auto result = build(host);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == SSHCommandBuilder::BuildError::invalidPort(port));
}

TEST_CASE("Une option avancée à saut de ligne est refusée", "[SSHCommandBuilder]") {
    const auto host = makeHost(
        "Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, std::nullopt, {"A=b\nProxyCommand=id"}
    );
    REQUIRE_FALSE(build(host).ok());
}

TEST_CASE("Un rebond invalide contamine l'hôte qui s'en sert", "[SSHCommandBuilder]") {
    const auto bastion = makeHost("Piège", "-oProxyCommand=id");
    const auto web = makeHost("Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, bastion.id);
    REQUIRE_FALSE(build(web, {bastion}).ok());
}

// MARK: - Transfert d'agent

TEST_CASE("Le transfert d'agent est posé explicitement, et coché par défaut", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1");
    REQUIRE(host.forwardAgent);
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "ForwardAgent=yes") != args.end());
}

TEST_CASE("Décoché, l'option est posée à `no` — pas simplement omise", "[SSHCommandBuilder]") {
    // L'omettre laisserait le `ssh_config` décider, et le maître de multiplexage figerait ce choix
    // pour toutes les sessions suivantes.
    auto host = makeHost("Web", "10.0.0.1");
    host.forwardAgent = false;
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(std::find(args.begin(), args.end(), "ForwardAgent=no") != args.end());
    REQUIRE(std::find(args.begin(), args.end(), "ForwardAgent=yes") == args.end());
}

TEST_CASE("Un ForwardAgent écrit dans la fiche l'emporte sur le nôtre", "[SSHCommandBuilder]") {
    const auto host = makeHost(
        "Web", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, std::nullopt, {"ForwardAgent=no"}
    );
    const auto result = build(host);
    REQUIRE(result.ok());
    const auto& args = result.value();
    const auto theirs = std::find(args.begin(), args.end(), "ForwardAgent=no");
    const auto ours = std::find(args.begin(), args.end(), "ForwardAgent=yes");
    REQUIRE(theirs != args.end());
    REQUIRE(ours != args.end());
    REQUIRE(std::distance(args.begin(), theirs) < std::distance(args.begin(), ours));
}

// MARK: - Renouvellement du maître

TEST_CASE("Une option figée par le maître exige d'en ouvrir un neuf", "[SSHCommandBuilder]") {
    const auto jump = makeHost("Bastion", "b.example.net");
    const auto before = makeHost("Web", "10.0.0.1", "deploy");
    auto after = before;

    const int field = GENERATE(0, 1, 2, 3);
    switch (field) {
        case 0: after.forwardAgent = false; break;
        case 1: after.identityFile = "/keys/id_ed25519"; break;
        case 2: after.proxyJumpID = jump.id; break;
        default: after.extraOptions = {"ServerAliveInterval=30"}; break;
    }

    const auto resolve = [jump](const Uuid& id) -> std::optional<TermixHost> {
        if (id == jump.id) return jump;
        return std::nullopt;
    };
    REQUIRE(SSHCommandBuilder::requiresFreshControlMaster(before, after, resolve));
}

TEST_CASE("Ce que le maître ne fige pas le laisse en place", "[SSHCommandBuilder]") {
    const auto before = makeHost("Web", "10.0.0.1", "deploy");
    auto after = before;
    after.name = "Serveur web";
    after.note = "à migrer";
    after.category = "Prod";
    after.isProduction = true;
    after.lastConnected = "2026-08-27T08:13:50Z";

    REQUIRE_FALSE(SSHCommandBuilder::requiresFreshControlMaster(before, after, [](const Uuid&) {
        return std::nullopt;
    }));
}

TEST_CASE("Changer de destination ne demande rien : le socket n'est déjà plus le même", "[SSHCommandBuilder]") {
    const auto before = makeHost("Web", "10.0.0.1", "deploy");
    auto after = before;
    after.hostName = "10.0.0.2";
    after.forwardAgent = false;

    REQUIRE_FALSE(SSHCommandBuilder::requiresFreshControlMaster(before, after, [](const Uuid&) {
        return std::nullopt;
    }));
}

// MARK: - Multiplexage

TEST_CASE("Sans chemin de socket, aucune option de multiplexage", "[SSHCommandBuilder]") {
    const auto result = build(makeHost("Web", "10.0.0.1"));
    REQUIRE(result.ok());
    for (const auto& arg : result.value()) {
        REQUIRE_FALSE(arg.starts_with("Control"));
    }
}

TEST_CASE("Les trois options de multiplexage sont posées, avant le --", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1");
    const auto result = SSHCommandBuilder::arguments(
        host, [](const Uuid&) { return std::nullopt; }, std::nullopt, std::string("/tmp/cm/%C")
    );
    REQUIRE(result.ok());
    REQUIRE(result.value() == Args{
        "-tt", "-o", "ForwardAgent=yes",
        "-o", "ControlMaster=auto", "-o", "ControlPath=/tmp/cm/%C", "-o", "ControlPersist=60",
        "--", "10.0.0.1",
    });
}

TEST_CASE("Les options de la fiche précèdent celles du multiplexage", "[SSHCommandBuilder]") {
    // `ssh` retient la **première** valeur obtenue pour une option : c'est ce qui permet à un
    // `ControlMaster=no` écrit dans la fiche de désactiver le multiplexage pour un serveur qui le
    // supporte mal, sans code dédié.
    const auto host = makeHost(
        "Vieux", "10.0.0.1", std::nullopt, std::nullopt, std::nullopt, std::nullopt, {"ControlMaster=no"}
    );
    const auto result = SSHCommandBuilder::arguments(
        host, [](const Uuid&) { return std::nullopt; }, std::nullopt, std::string("/tmp/cm/%C")
    );
    REQUIRE(result.ok());
    const auto& args = result.value();
    const auto theirs = std::find(args.begin(), args.end(), "ControlMaster=no");
    const auto ours = std::find(args.begin(), args.end(), "ControlMaster=auto");
    REQUIRE(theirs != args.end());
    REQUIRE(ours != args.end());
    REQUIRE(std::distance(args.begin(), theirs) < std::distance(args.begin(), ours));
}

TEST_CASE("Le cd de reprise reste le tout dernier argument", "[SSHCommandBuilder]") {
    const auto host = makeHost("Web", "10.0.0.1");
    const auto result = SSHCommandBuilder::arguments(
        host, [](const Uuid&) { return std::nullopt; }, std::string("/srv/app"), std::string("/tmp/cm/%C")
    );
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(args.back().starts_with("cd -- '/srv/app'"));
    REQUIRE(args[args.size() - 2] == "10.0.0.1");
}

// MARK: - Endpoint du canal de contrôle

TEST_CASE("Les options interdisent toute connexion neuve", "[ControlEndpoint]") {
    // Le cœur du canal : sans maître vivant, `ssh` retomberait sur une connexion complète, donc
    // 2FA rejouée et clé FIDO qui clignote pour un simple clic dans l'app.
    const auto result = SSHCommandBuilder::controlEndpoint(makeHost("Web", "10.0.0.1"), "/tmp/cm/%C");
    REQUIRE(result.ok());
    const auto& options = result.value().options;
    REQUIRE(std::find(options.begin(), options.end(), "ProxyCommand=/usr/bin/false") != options.end());
    REQUIRE(std::find(options.begin(), options.end(), "ControlMaster=no") != options.end());
    REQUIRE(std::find(options.begin(), options.end(), "BatchMode=yes") != options.end());
    REQUIRE(std::find(options.begin(), options.end(), "ControlPath=/tmp/cm/%C") != options.end());
}

TEST_CASE("Le port suit, parce que %C en dépend", "[ControlEndpoint]") {
    // `%C` est le condensé de `%l%h%p%r` : oublier le port désignerait un autre socket, donc
    // aucun, et le canal se croirait indisponible alors qu'une session est ouverte.
    const auto host = makeHost("Web", "10.0.0.1", "deploy", 2222);
    const auto result = SSHCommandBuilder::controlEndpoint(host, "/tmp/cm/%C");
    REQUIRE(result.ok());
    const auto& endpoint = result.value();
    REQUIRE(std::find(endpoint.options.begin(), endpoint.options.end(), "2222") != endpoint.options.end());
    REQUIRE(endpoint.destination == "deploy@10.0.0.1");
}

TEST_CASE("Ni clé ni rebond : ils n'entrent pas dans %C et le canal ne se connecte pas", "[ControlEndpoint]") {
    const auto bastion = makeHost("Bastion", "b.example.net");
    const auto host = makeHost(
        "Web", "10.0.0.1", std::nullopt, std::nullopt, "/keys/id_ed25519", bastion.id, {"ServerAliveInterval=30"}
    );
    const auto result = SSHCommandBuilder::controlEndpoint(host, "/tmp/cm/%C");
    REQUIRE(result.ok());
    const auto& options = result.value().options;
    REQUIRE(std::find(options.begin(), options.end(), "-i") == options.end());
    REQUIRE(std::find(options.begin(), options.end(), "-J") == options.end());
    REQUIRE(std::find(options.begin(), options.end(), "ServerAliveInterval=30") == options.end());
}

TEST_CASE("Une commande part sans tty, après un --", "[ControlEndpoint]") {
    const auto result = SSHCommandBuilder::controlEndpoint(makeHost("Web", "10.0.0.1"), "/tmp/cm/%C");
    REQUIRE(result.ok());
    const auto args = result.value().runArguments("uptime");
    REQUIRE(std::find(args.begin(), args.end(), "-T") != args.end());
    const auto dash = std::find(args.begin(), args.end(), "--");
    REQUIRE(dash != args.end());
    REQUIRE(Args(dash, args.end()) == Args{"--", "10.0.0.1", "uptime"});
}

TEST_CASE("Le verbe de multiplexage ne porte pas de commande", "[ControlEndpoint]") {
    const auto result = SSHCommandBuilder::controlEndpoint(makeHost("Web", "10.0.0.1"), "/tmp/cm/%C");
    REQUIRE(result.ok());
    const auto args = result.value().verbArguments("check");
    REQUIRE(Args(args.end() - 4, args.end()) == Args{"-O", "check", "--", "10.0.0.1"});
}

TEST_CASE("Une fiche piégée est refusée ici aussi", "[ControlEndpoint]") {
    const auto host = makeHost("Piège", "-oProxyCommand=touch /tmp/pwned");
    REQUIRE_FALSE(SSHCommandBuilder::controlEndpoint(host, "/tmp/cm/%C").ok());
}

// MARK: - Intégration avec ShellIntegration (ShellIntegrationTests.swift, section « reprise »)

TEST_CASE("Le répertoire de reprise arrive en dernier argument de ssh", "[SSHCommandBuilder][ShellIntegration]") {
    const auto host = makeHost("Web", "10.0.0.1", "deploy");
    const auto result = SSHCommandBuilder::arguments(
        host, [](const Uuid&) { return std::nullopt; }, std::string("/var/www")
    );
    REQUIRE(result.ok());
    const auto& args = result.value();
    REQUIRE(args.back() == ShellIntegration::resumeCommand("/var/www"));
    const auto dash = std::find(args.begin(), args.end(), "--");
    REQUIRE(dash != args.end());
    REQUIRE(*(dash + 1) == "deploy@10.0.0.1");
}

TEST_CASE("Sans répertoire, aucune commande distante n'est ajoutée", "[SSHCommandBuilder][ShellIntegration]") {
    const auto result = build(makeHost("Web", "10.0.0.1"));
    REQUIRE(result.ok());
    REQUIRE(result.value().back() == "10.0.0.1");
}

TEST_CASE("Un répertoire à caractère de contrôle est refusé", "[SSHCommandBuilder][ShellIntegration]") {
    const auto host = makeHost("Web", "10.0.0.1");
    const auto result = SSHCommandBuilder::arguments(
        host, [](const Uuid&) { return std::nullopt; }, std::string("/tmp\nrm -rf /")
    );
    REQUIRE_FALSE(result.ok());
}
