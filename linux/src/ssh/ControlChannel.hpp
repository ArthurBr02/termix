#pragma once

#include "support/Uuid.hpp"

#include <string>
#include <vector>

namespace termix {

/// Ce qu'il faut pour parler au canal de contrôle d'un hôte, figé à la construction — comme
/// `SSHTarget`, pour qu'une fiche modifiée ne change pas sous les pieds d'un canal ouvert.
///
/// Type pur : seule la construction des lignes de commande vit ici. L'acteur qui ouvre réellement
/// le canal (`probe`, `run`, `write`, sur `QProcess`) est un composant applicatif et atterrit avec
/// le reste de L3, pas avec les types purs de L0.
struct ControlEndpoint {
    Uuid hostID;
    std::string displayName;
    std::vector<std::string> options;
    /// À l'identique de la session, sans quoi `%C` désignerait un autre socket.
    std::string destination;

    friend bool operator==(const ControlEndpoint&, const ControlEndpoint&) = default;

    /// `-T` : sans tty, le shell distant est non interactif, donc sans historique ni `.bashrc`.
    ///
    /// Trois formes distinctes en Swift (`arguments(running:)`, `arguments(verb:)`,
    /// `arguments(subsystem:)`) grâce aux étiquettes d'argument ; le C++ n'en a pas, d'où trois
    /// noms de méthode plutôt qu'une surcharge fragile sur un unique paramètre `std::string`.
    [[nodiscard]] std::vector<std::string> runArguments(const std::string& command) const;

    [[nodiscard]] std::vector<std::string> verbArguments(const std::string& verb) const;

    /// `ssh -s hôte sftp` : le sous-système parle son protocole binaire sur l'entrée et la sortie
    /// standard, par la connexion déjà ouverte.
    [[nodiscard]] std::vector<std::string> subsystemArguments(const std::string& subsystem) const;
};

}  // namespace termix
