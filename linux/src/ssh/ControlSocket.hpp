#pragma once

#include "support/Result.hpp"

#include <sys/types.h>

#include <string>
#include <vector>

namespace termix {

/// Emplacement du socket de multiplexage `ssh`, et sa mise en place.
///
/// Quiconque atteint ce socket ouvre une session sur l'hôte *sans authentification* : d'où le `0700`
/// vérifié à chaque usage, et pas seulement à la création. Un socket Unix doit par ailleurs tenir
/// dans `sockaddr_un.sun_path`, 108 octets sur Linux — d'où `~/.termix/cm` et son repli `/tmp`.
namespace ControlSocket {

/// 108 octets de `sun_path` sur Linux, contre 104 sur macOS ; la marge de sécurité est la même des
/// deux côtés, et le repli `/tmp` reste nécessaire dans les deux cas.
inline constexpr std::size_t maximumPathLength = 104;

/// `%C` fait 40 caractères (SHA-1 hexadécimal) ; on en réserve 64 pour ne pas dépendre du condensé
/// qu'OpenSSH choisira demain.
inline constexpr std::size_t tokenLength = 64;

/// Laissé littéral : `ssh` le développe à l'identique pour la session et pour le canal.
inline constexpr const char* token = "%C";

struct SocketError {
    enum class Kind { NoCandidateFits, NotADirectory, ForeignOwner, CreationFailed };

    Kind kind;
    /// Chemin fautif ; le plus long des candidats pour `NoCandidateFits`.
    std::string path;
    /// Pertinent seulement pour `CreationFailed`.
    std::string reason;

    friend bool operator==(const SocketError&, const SocketError&) = default;

    [[nodiscard]] static SocketError noCandidateFits(std::string longest);
    [[nodiscard]] static SocketError notADirectory(std::string path);
    [[nodiscard]] static SocketError foreignOwner(std::string path);
    [[nodiscard]] static SocketError creationFailed(std::string path, std::string reason);

    [[nodiscard]] std::string message() const;
};

/// Une racine qui existe déjà, et les dossiers que Termix y crée — donc ceux dont il a la charge
/// des droits. On ne vérifie ni ne corrige `/tmp` ou le dossier personnel.
struct Candidate {
    std::string root;
    std::vector<std::string> components;

    friend bool operator==(const Candidate&, const Candidate&) = default;

    [[nodiscard]] std::string directory() const;
    /// Chemin du socket, `%C` non développé.
    [[nodiscard]] std::string socketPath() const;
    /// Longueur qu'aura le chemin une fois `%C` développé par `ssh`.
    [[nodiscard]] std::size_t expandedLength() const;
    [[nodiscard]] bool fits() const;
};

/// Emplacements possibles, du plus souhaitable au repli.
[[nodiscard]] std::vector<Candidate> candidates(const std::string& home, uid_t uid);

/// Premier emplacement dont le chemin de socket tient. Pur : ne touche pas au disque.
[[nodiscard]] Result<Candidate, SocketError> candidate(const std::string& home, uid_t uid);

/// Crée le dossier au besoin, vérifie qu'il est bien à nous, et rend le `ControlPath`.
/// Idempotent et bon marché : deux `lstat` dans le cas courant, donc rejouable à chaque session.
[[nodiscard]] Result<std::string, SocketError> prepared(const std::string& home, uid_t uid);

/// Même chose, pour l'utilisateur et le dossier personnel courants.
[[nodiscard]] Result<std::string, SocketError> prepared();

}  // namespace ControlSocket

}  // namespace termix
