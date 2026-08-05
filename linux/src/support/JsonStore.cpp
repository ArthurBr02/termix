#include "support/JsonStore.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace termix {

StoreError StoreError::schemaTooRecent(std::string filename, int found, int supported) {
    return StoreError{Kind::SchemaTooRecent, std::move(filename), found, supported, {}};
}

StoreError StoreError::unreadable(std::string filename, std::string reason) {
    return StoreError{Kind::Unreadable, std::move(filename), 0, 0, std::move(reason)};
}

std::string StoreError::message() const {
    switch (kind) {
    case Kind::SchemaTooRecent:
        return "« " + filename + " » a été écrit par une version plus récente de Termix (schéma " +
               std::to_string(found) + ", cette version en gère " + std::to_string(supported) +
               "). Le fichier est laissé intact.";
    case Kind::Unreadable:
        return "« " + filename + " » est illisible : " + reason;
    }
    return {};
}

Result<std::string, std::string> JsonStore::readFile(const std::filesystem::path& path) const {
    std::ifstream file(path, std::ios::binary);
    if (!file) return fail(std::string(std::strerror(errno)));

    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad()) return fail(std::string(std::strerror(errno)));
    return buffer.str();
}

Result<void, std::string> JsonStore::writeFileAtomically(
    const std::filesystem::path& path, const std::string& content
) const {
    const auto tempPath = path.string() + ".tmp-" + std::to_string(::getpid());

    {
        std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
        if (!file) return fail(std::string(std::strerror(errno)));
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!file) {
            std::error_code ignored;
            std::filesystem::remove(tempPath, ignored);
            return fail(std::string(std::strerror(errno)));
        }
    }

    std::error_code renameError;
    std::filesystem::rename(tempPath, path, renameError);
    if (renameError) {
        std::error_code ignored;
        std::filesystem::remove(tempPath, ignored);
        return fail(renameError.message());
    }
    return Result<void, std::string>::success();
}

}  // namespace termix
