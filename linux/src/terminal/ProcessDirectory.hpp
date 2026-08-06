#pragma once

#include <sys/types.h>

#include <optional>
#include <string>

namespace termix {

/// Répertoire courant d'un processus local, lu dans le noyau.
///
/// L'OSC 7 est la seule voie possible pour un hôte distant, mais en local il dépend d'une
/// intégration shell que rien ne garantit d'avoir chargée. Plutôt que de dépendre du shell utilisé,
/// on lit `/proc/<pid>/cwd` — exact, immédiat, indépendant du shell.
namespace ProcessDirectory {

std::optional<std::string> current(pid_t pid);

}  // namespace ProcessDirectory

}  // namespace termix
