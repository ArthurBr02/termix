#include "ssh/SSHCommandBuilder.hpp"

#include "ssh/ShellIntegration.hpp"

#include <cstdlib>
#include <pwd.h>
#include <set>

namespace termix {
namespace SSHCommandBuilder {
namespace {

std::string trimSpacesAndTabs(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    const auto last = text.find_last_not_of(" \t");
    return std::string(text.substr(first, last - first + 1));
}

/// Couvre l'ASCII (0x00–0x1F, 0x7F), seul bloc dont un shell distant ferait quelque chose : les
/// octets de continuation UTF-8 (>= 0x80) ne tombent jamais dedans, donc un accent ne déclenche
/// jamais ce contrôle.
bool hasControlCharacter(const std::string& value) {
    for (const unsigned char c : value) {
        if (c < 0x20 || c == 0x7F) return true;
    }
    return false;
}

/// Équivalent de `(path as NSString).expandingTildeInPath` : développe un `~` ou `~utilisateur` de
/// tête. Un chemin qui n'en porte pas, ou dont l'utilisateur est inconnu, traverse inchangé.
std::string expandTilde(const std::string& path) {
    if (path.empty() || path.front() != '~') return path;

    if (path.size() == 1 || path[1] == '/') {
        const char* home = std::getenv("HOME");
        return (home ? std::string(home) : std::string{}) + path.substr(1);
    }

    const auto slash = path.find('/');
    const auto username = path.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
    if (const auto* entry = getpwnam(username.c_str())) {
        const auto rest = slash == std::string::npos ? std::string{} : path.substr(slash);
        return std::string(entry->pw_dir) + rest;
    }
    return path;
}

Result<void, BuildError> checkNoControlCharacters(const std::string& field, const std::string& value) {
    if (hasControlCharacter(value)) {
        return fail(BuildError::invalidValue(field, value, "caractère de contrôle interdit"));
    }
    return Result<void, BuildError>::success();
}

Result<void, BuildError> checkDestinationComponent(const std::string& field, const std::string& value) {
    auto controls = checkNoControlCharacters(field, value);
    if (!controls.ok()) return controls;

    if (value.find(' ') != std::string::npos || value.find('\t') != std::string::npos) {
        return fail(BuildError::invalidValue(field, value, "espace interdite"));
    }
    // Une valeur commençant par un tiret serait relue par `ssh` comme une option.
    if (!value.empty() && value.front() == '-') {
        return fail(BuildError::invalidValue(field, value, "ne peut pas commencer par « - »"));
    }
    return Result<void, BuildError>::success();
}

Result<void, BuildError> validate(const TermixHost& host) {
    if (trimSpacesAndTabs(host.hostName).empty()) return fail(BuildError::emptyHostName());

    // Adresse et utilisateur finissent dans la destination, seul endroit où `ssh` pourrait relire
    // une valeur comme un drapeau, et où une espace couperait l'argument en deux.
    auto hostCheck = checkDestinationComponent("adresse", host.hostName);
    if (!hostCheck.ok()) return hostCheck;
    if (host.user && !host.user->empty()) {
        auto userCheck = checkDestinationComponent("utilisateur", *host.user);
        if (!userCheck.ok()) return userCheck;
    }

    // Clé et options avancées sont passées comme argument de `-i` et `-o` : `getopt` les consomme
    // entières, donc espaces et tirets y sont sans danger — et légitimes. Un `ProxyCommand` ou un
    // chemin de clé à espaces doivent passer.
    if (host.identityFile && !host.identityFile->empty()) {
        auto keyCheck = checkNoControlCharacters("clé", *host.identityFile);
        if (!keyCheck.ok()) return keyCheck;
    }
    for (const auto& option : host.extraOptions) {
        if (option.empty()) continue;
        auto optionCheck = checkNoControlCharacters("option", option);
        if (!optionCheck.ok()) return optionCheck;
    }
    return Result<void, BuildError>::success();
}

Result<std::optional<int>, BuildError> checkedPort(const std::optional<int>& port) {
    if (!port) return std::optional<int>{std::nullopt};
    if (*port < 1 || *port > 65535) return fail(BuildError::invalidPort(*port));
    return std::optional<int>{*port};
}

/// Chaîne de rebonds au format `-J`, séparée par des virgules.
Result<std::optional<std::string>, BuildError> jumpSpecification(const TermixHost& host, const Resolve& resolve) {
    if (!host.proxyJumpID) return std::optional<std::string>{std::nullopt};

    std::vector<std::string> hops;
    std::set<Uuid> visited{host.id};
    std::vector<std::string> names{host.name};
    std::optional<Uuid> next = host.proxyJumpID;

    while (next) {
        const auto jump = resolve(*next);
        if (!jump) return fail(BuildError::unknownProxyJump());
        names.push_back(jump->name);
        if (!visited.insert(*next).second) return fail(BuildError::proxyJumpCycle(names));
        if (hops.size() >= static_cast<std::size_t>(maximumJumpDepth)) {
            return fail(BuildError::proxyJumpCycle(names));
        }

        auto validated = validate(*jump);
        if (!validated.ok()) return fail(validated.error());

        std::string hop = destination(*jump);
        auto port = checkedPort(jump->port);
        if (!port.ok()) return fail(port.error());
        if (port.value()) hop += ":" + std::to_string(*port.value());

        hops.push_back(hop);
        next = jump->proxyJumpID;
    }

    if (hops.empty()) return std::optional<std::string>{std::nullopt};
    std::string joined;
    for (std::size_t i = 0; i < hops.size(); ++i) {
        if (i > 0) joined += ",";
        joined += hops[i];
    }
    return std::optional<std::string>{joined};
}

}  // namespace

std::string BuildError::message() const {
    switch (kind) {
    case Kind::UnknownHost:
        return "ce serveur n'existe plus";
    case Kind::EmptyHostName:
        return "l'adresse de l'hôte est vide";
    case Kind::InvalidValue:
        return "« " + field + " » : " + reason + " (« " + value + " »)";
    case Kind::InvalidPort:
        return "port hors bornes : " + std::to_string(port);
    case Kind::UnknownProxyJump:
        return "l'hôte de rebond n'existe plus";
    case Kind::ProxyJumpCycle: {
        std::string joined;
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (i > 0) joined += " → ";
            joined += names[i];
        }
        return "les rebonds tournent en rond : " + joined;
    }
    }
    return {};
}

BuildError BuildError::unknownHost() { return BuildError{Kind::UnknownHost, {}, {}, {}, 0, {}}; }
BuildError BuildError::emptyHostName() { return BuildError{Kind::EmptyHostName, {}, {}, {}, 0, {}}; }

BuildError BuildError::invalidValue(std::string field, std::string value, std::string reason) {
    return BuildError{Kind::InvalidValue, std::move(field), std::move(value), std::move(reason), 0, {}};
}

BuildError BuildError::invalidPort(int port) {
    return BuildError{Kind::InvalidPort, {}, {}, {}, port, {}};
}

BuildError BuildError::unknownProxyJump() { return BuildError{Kind::UnknownProxyJump, {}, {}, {}, 0, {}}; }

BuildError BuildError::proxyJumpCycle(std::vector<std::string> names) {
    return BuildError{Kind::ProxyJumpCycle, {}, {}, {}, 0, std::move(names)};
}

std::string destination(const TermixHost& host) {
    if (!host.user || host.user->empty()) return host.hostName;
    return *host.user + "@" + host.hostName;
}

std::vector<std::string> multiplexingOptions(const std::string& controlPath) {
    return {
        "-o", "ControlMaster=auto",
        "-o", "ControlPath=" + controlPath,
        "-o", "ControlPersist=" + std::to_string(controlPersistSeconds),
    };
}

Result<std::vector<std::string>, BuildError> arguments(
    const TermixHost& host,
    const Resolve& resolve,
    std::optional<std::string> initialDirectory,
    std::optional<std::string> controlPath
) {
    auto validated = validate(host);
    if (!validated.ok()) return fail(validated.error());

    std::vector<std::string> args{"-tt"};

    auto port = checkedPort(host.port);
    if (!port.ok()) return fail(port.error());
    if (port.value()) {
        args.push_back("-p");
        args.push_back(std::to_string(*port.value()));
    }

    if (host.identityFile && !host.identityFile->empty()) {
        args.push_back("-i");
        args.push_back(expandTilde(*host.identityFile));
    }

    auto jump = jumpSpecification(host, resolve);
    if (!jump.ok()) return fail(jump.error());
    if (jump.value()) {
        args.push_back("-J");
        args.push_back(*jump.value());
    }

    // Avant les nôtres : `ssh` retient la première valeur obtenue, donc un `ControlMaster=no` dans
    // la fiche désactive le multiplexage pour cet hôte.
    for (const auto& option : host.extraOptions) {
        if (option.empty()) continue;
        args.push_back("-o");
        args.push_back(option);
    }
    // Posé explicitement plutôt que laissé au `ssh_config` : le maître de multiplexage fige la
    // valeur qu'il avait à sa naissance et l'impose à toutes les sessions qui s'y grefferont.
    args.push_back("-o");
    args.push_back(host.forwardAgent ? "ForwardAgent=yes" : "ForwardAgent=no");

    if (controlPath) {
        const auto mux = multiplexingOptions(*controlPath);
        args.insert(args.end(), mux.begin(), mux.end());
    }

    // `--` ferme l'analyse d'options : même si la validation laissait passer quelque chose, la
    // destination ne pourra pas être relue comme un drapeau.
    args.push_back("--");
    args.push_back(destination(host));

    if (initialDirectory && !initialDirectory->empty()) {
        // Passer le `cd` dans la commande distante plutôt que de le taper dans le terminal après
        // coup : c'est atomique, et surtout ça ne risque pas d'atterrir dans une invite de mot de
        // passe si la connexion en demande un.
        auto check = checkNoControlCharacters("répertoire", *initialDirectory);
        if (!check.ok()) return fail(check.error());
        args.push_back(ShellIntegration::resumeCommand(*initialDirectory));
    }

    return args;
}

bool requiresFreshControlMaster(const TermixHost& previous, const TermixHost& host, const Resolve& resolve) {
    // Court-circuit : destination ou port différents, donc `%C` différent — le maître en place
    // n'est de toute façon pas celui que la nouvelle session rejoindrait, il n'y a rien à tuer.
    if (destination(previous) != destination(host) || previous.port != host.port) return false;

    const auto before = arguments(previous, resolve);
    const auto after = arguments(host, resolve);
    if (!before.ok() || !after.ok()) return before.ok() != after.ok();
    return before.value() != after.value();
}

Result<ControlEndpoint, BuildError> controlEndpoint(const TermixHost& host, const std::string& controlPath) {
    auto validated = validate(host);
    if (!validated.ok()) return fail(validated.error());

    std::vector<std::string> options{
        "-o", "ControlPath=" + controlPath,
        "-o", "ControlMaster=no",
        "-o", "BatchMode=yes",
        // La pièce maîtresse : sans maître vivant, la connexion de secours de `ssh` échoue ici
        // même, sans réseau ni authentification, au lieu de rejouer une 2FA.
        "-o", "ProxyCommand=/usr/bin/false",
    };

    auto port = checkedPort(host.port);
    if (!port.ok()) return fail(port.error());
    if (port.value()) {
        options.push_back("-p");
        options.push_back(std::to_string(*port.value()));
    }

    return ControlEndpoint{host.id, host.name, options, destination(host)};
}

}  // namespace SSHCommandBuilder
}  // namespace termix
