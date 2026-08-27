#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace termix {

/// Répertoire de travail annoncé par une séquence OSC 7.
struct HostDirectory {
    /// Nom d'hôte annoncé. Vide quand le shell émet `file:///chemin`, ce qui est fréquent et légal.
    std::string host;
    /// Chemin absolu, pourcent-décodé.
    std::string path;

    friend bool operator==(const HostDirectory&, const HostDirectory&) = default;
};

/// Décodeur de la charge utile d'un OSC 7 (`ESC ] 7 ; file://hôte/chemin BEL`).
///
/// libvterm ne reconnaît pas l'OSC 7 : la charge utile arrive brute par `VTermStateFallbacks`, et
/// c'est ici qu'elle est validée et décodée.
///
/// Volontairement strict. Le cwd sert de cible aux dépôts de fichiers ; un chemin approximatif
/// ferait atterrir un fichier au mauvais endroit sur un serveur. En cas de doute on ne rend rien,
/// et l'appelant retombe sur la boîte de destination explicite.
namespace Osc7Parser {

std::optional<HostDirectory> parse(std::string_view payload);

}  // namespace Osc7Parser

}  // namespace termix
