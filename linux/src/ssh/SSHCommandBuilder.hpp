#pragma once

#include "ssh/ControlChannel.hpp"
#include "ssh/TermixHost.hpp"
#include "support/Result.hpp"
#include "support/Uuid.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Construit la ligne de commande `ssh` d'un hôte Termix.
///
/// Type pur, et c'est délibéré : c'est ici que se joue la sûreté de l'invocation. Termix ne passe
/// par aucun shell — `ssh` est exécuté directement — donc il n'y a pas d'injection de commande
/// possible. Le risque réel est ailleurs : une **injection d'argument**, une valeur commençant par
/// `-` que `ssh` prendrait pour une option. Un `hostName` valant `-oProxyCommand=…` suffirait. D'où
/// la validation stricte et le `--` avant la destination.
namespace SSHCommandBuilder {

inline constexpr const char* executable = "/usr/bin/ssh";

/// Au-delà, c'est une boucle de rebonds qu'on n'a pas su détecter autrement.
inline constexpr int maximumJumpDepth = 8;

/// Survie du maître après sa dernière session : assez pour couvrir une reconnexion immédiate.
inline constexpr int controlPersistSeconds = 60;

struct BuildError {
    enum class Kind {
        UnknownHost,
        EmptyHostName,
        InvalidValue,
        InvalidPort,
        UnknownProxyJump,
        ProxyJumpCycle,
    };

    Kind kind;
    // Pertinents seulement pour `InvalidValue`.
    std::string field;
    std::string value;
    std::string reason;
    // Pertinent seulement pour `InvalidPort`.
    int port = 0;
    // Pertinent seulement pour `ProxyJumpCycle`.
    std::vector<std::string> names;

    friend bool operator==(const BuildError&, const BuildError&) = default;

    [[nodiscard]] static BuildError unknownHost();
    [[nodiscard]] static BuildError emptyHostName();
    [[nodiscard]] static BuildError invalidValue(std::string field, std::string value, std::string reason);
    [[nodiscard]] static BuildError invalidPort(int port);
    [[nodiscard]] static BuildError unknownProxyJump();
    [[nodiscard]] static BuildError proxyJumpCycle(std::vector<std::string> names);

    [[nodiscard]] std::string message() const;
};

/// Donne un hôte par identifiant, pour suivre la chaîne de rebonds.
using Resolve = std::function<std::optional<TermixHost>(const Uuid&)>;

/// - Parameter host: fiche à joindre.
/// - Parameter resolve: donne un hôte par identifiant, pour suivre la chaîne de rebonds.
/// - Parameter initialDirectory: répertoire où se placer avant de rendre la main au shell. Sert à
///   la reconnexion : on retrouve l'endroit où la session avait été coupée.
/// - Parameter controlPath: `ControlPath` du multiplexage, `%C` non développé. `std::nullopt`
///   désactive le multiplexage — ce que fait Termix quand le dossier de sockets n'a pas pu être
///   sécurisé.
[[nodiscard]] Result<std::vector<std::string>, BuildError> arguments(
    const TermixHost& host,
    const Resolve& resolve,
    std::optional<std::string> initialDirectory = std::nullopt,
    std::optional<std::string> controlPath = std::nullopt
);

/// Vrai si passer de `previous` à `host` demande de tuer le maître de multiplexage en place.
///
/// `%C` ne condense que destination et port : toute autre différence laisse la session se
/// raccrocher à un maître qui impose encore les options de sa naissance.
[[nodiscard]] bool requiresFreshControlMaster(
    const TermixHost& previous, const TermixHost& host, const Resolve& resolve
);

/// `[utilisateur@]hôte`, ce que `ssh` attend comme destination.
[[nodiscard]] std::string destination(const TermixHost& host);

/// Posées sur **toutes** les sessions : en opt-in, le canal serait absent partout sans qu'on sache
/// pourquoi.
[[nodiscard]] std::vector<std::string> multiplexingOptions(const std::string& controlPath);

/// Destination et port doivent être **exactement** ceux de la session : `%C` condense `%l%h%p%r`.
/// Le reste de la fiche n'y entre pas, et le canal ne se connecte jamais lui-même.
[[nodiscard]] Result<ControlEndpoint, BuildError> controlEndpoint(
    const TermixHost& host, const std::string& controlPath
);

}  // namespace SSHCommandBuilder

}  // namespace termix
