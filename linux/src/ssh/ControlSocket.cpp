#include "ssh/ControlSocket.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace termix::ControlSocket {

SocketError SocketError::noCandidateFits(std::string longest) {
    return SocketError{Kind::NoCandidateFits, std::move(longest), {}};
}

SocketError SocketError::notADirectory(std::string path) {
    return SocketError{Kind::NotADirectory, std::move(path), {}};
}

SocketError SocketError::foreignOwner(std::string path) {
    return SocketError{Kind::ForeignOwner, std::move(path), {}};
}

SocketError SocketError::creationFailed(std::string path, std::string reason) {
    return SocketError{Kind::CreationFailed, std::move(path), std::move(reason)};
}

std::string SocketError::message() const {
    switch (kind) {
        case Kind::NoCandidateFits:
            return "aucun emplacement de socket ne tient dans la limite du système (" + path + ")";
        case Kind::NotADirectory:
            return "« " + path + " » existe et n'est pas un dossier";
        case Kind::ForeignOwner:
            return "« " + path + " » appartient à quelqu'un d'autre";
        case Kind::CreationFailed:
            return "création de « " + path + " » impossible : " + reason;
    }
    return {};
}

std::string Candidate::directory() const {
    std::string path = root;
    for (const auto& component : components) path += "/" + component;
    return path;
}

std::string Candidate::socketPath() const { return directory() + "/" + token; }

std::size_t Candidate::expandedLength() const { return directory().size() + 1 + tokenLength; }

bool Candidate::fits() const { return expandedLength() <= maximumPathLength; }

std::vector<Candidate> candidates(const std::string& home, uid_t uid) {
    return {
        Candidate{home, {".termix", "cm"}},
        Candidate{"/tmp", {".termix-" + std::to_string(uid), "cm"}},
    };
}

Result<Candidate, SocketError> candidate(const std::string& home, uid_t uid) {
    const auto all = candidates(home, uid);
    for (const auto& entry : all) {
        if (entry.fits()) return entry;
    }
    return fail(SocketError::noCandidateFits(all.empty() ? std::string{} : all.back().socketPath()));
}

namespace {

/// Un dossier, à nous seuls.
Result<void, SocketError> secure(const std::string& path, uid_t uid) {
    struct stat info{};
    // `lstat` et non `stat` : un lien symbolique posé là doit se voir, pas être suivi.
    if (::lstat(path.c_str(), &info) != 0) {
        if (::mkdir(path.c_str(), 0700) != 0) {
            return fail(SocketError::creationFailed(path, std::strerror(errno)));
        }
        // Après `mkdir` : un umask exotique pourrait avoir retiré des bits de 0700.
        if (::chmod(path.c_str(), 0700) != 0) {
            return fail(SocketError::creationFailed(path, std::strerror(errno)));
        }
        return Result<void, SocketError>::success();
    }

    if (!S_ISDIR(info.st_mode)) return fail(SocketError::notADirectory(path));
    if (info.st_uid != uid) return fail(SocketError::foreignOwner(path));

    // Le dossier est à nous mais s'est ouvert : on referme plutôt que d'abandonner.
    if ((info.st_mode & 0077) != 0 && ::chmod(path.c_str(), 0700) != 0) {
        return fail(SocketError::creationFailed(path, std::strerror(errno)));
    }
    return Result<void, SocketError>::success();
}

}  // namespace

Result<std::string, SocketError> prepared(const std::string& home, uid_t uid) {
    const auto chosen = candidate(home, uid);
    if (!chosen.ok()) return fail(chosen.error());

    std::string path = chosen.value().root;
    for (const auto& component : chosen.value().components) {
        path += "/" + component;
        const auto secured = secure(path, uid);
        if (!secured.ok()) return fail(secured.error());
    }
    return chosen.value().socketPath();
}

Result<std::string, SocketError> prepared() {
    const char* home = std::getenv("HOME");
    return prepared(home ? home : "", ::getuid());
}

}  // namespace termix::ControlSocket
