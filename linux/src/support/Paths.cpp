#include "support/Paths.hpp"

#include <cstdlib>
#include <pwd.h>
#include <unistd.h>

namespace termix {

std::filesystem::path Paths::configDirectory() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "termix";
    }

    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config" / "termix";
    }

    // Ni XDG_CONFIG_HOME ni HOME : dernier repli sur le répertoire personnel du compte courant.
    if (const auto* entry = getpwuid(getuid())) {
        return std::filesystem::path(entry->pw_dir) / ".config" / "termix";
    }
    return std::filesystem::path(".config") / "termix";
}

std::filesystem::path Paths::cacheDirectory() {
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "termix";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".cache" / "termix";
    }
    if (const auto* entry = getpwuid(getuid())) {
        return std::filesystem::path(entry->pw_dir) / ".cache" / "termix";
    }
    return std::filesystem::path(".cache") / "termix";
}

}  // namespace termix
