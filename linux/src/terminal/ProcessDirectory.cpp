#include "terminal/ProcessDirectory.hpp"

#include <climits>
#include <cstdio>
#include <unistd.h>

namespace termix {

namespace ProcessDirectory {

std::optional<std::string> current(pid_t pid) {
    if (pid <= 0) return std::nullopt;

    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/cwd", static_cast<int>(pid));

    char target[PATH_MAX];
    const ssize_t written = readlink(path, target, sizeof(target) - 1);
    // Le processus a pu mourir entre-temps, ou /proc être absent (sandbox, autre noyau) ; un
    // chemin qu'on n'a pas pu lire n'est pas exploitable.
    if (written <= 0) return std::nullopt;

    return std::string(target, static_cast<size_t>(written));
}

}  // namespace ProcessDirectory

}  // namespace termix
