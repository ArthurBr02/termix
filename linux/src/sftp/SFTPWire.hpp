#pragma once

#include "support/Result.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace termix {

/// Le protocole SFTP version 3, encodé et décodé à la main.
///
/// Type pur : pas de réseau, pas de processus, pas d'UI. C'est ce qui permet d'éprouver le format
/// sans serveur — et c'est là que se joue la correction, un champ de longueur mal lu suffisant à
/// désynchroniser le flux pour de bon.
///
/// Version 3 et pas au-delà : c'est celle qu'`sftp-server` d'OpenSSH parle, partout.
namespace SFTPWire {

inline constexpr std::uint32_t version = 3;

/// Au-delà, c'est que la longueur lue n'en est pas une. Le serveur d'OpenSSH n'envoie jamais plus
/// de 256 Kio par paquet.
inline constexpr std::uint32_t maximumPacketLength = 4 * 1024 * 1024;

enum class Kind : std::uint8_t {
    Initialize = 1,
    Version = 2,
    Open = 3,
    Close = 4,
    Read = 5,
    Write = 6,
    Lstat = 7,
    Setstat = 9,
    Opendir = 11,
    Readdir = 12,
    Remove = 13,
    Mkdir = 14,
    Rmdir = 15,
    Realpath = 16,
    Stat = 17,
    Rename = 18,
    Status = 101,
    Handle = 102,
    Data = 103,
    Name = 104,
    Attributes = 105,
};

[[nodiscard]] std::optional<Kind> kindFromRaw(std::uint8_t raw);

/// Drapeaux d'ouverture, combinables par simple OU binaire — l'équivalent numérique de
/// l'`OptionSet` Swift, qui n'apporte ici rien de plus qu'un nom pour chaque bit.
namespace OpenFlags {
inline constexpr std::uint32_t read = 0x0000'0001;
inline constexpr std::uint32_t write = 0x0000'0002;
inline constexpr std::uint32_t append = 0x0000'0004;
inline constexpr std::uint32_t create = 0x0000'0008;
inline constexpr std::uint32_t truncate = 0x0000'0010;
inline constexpr std::uint32_t exclusive = 0x0000'0020;
}  // namespace OpenFlags

/// Attributs d'un fichier. Tout est optionnel : le serveur n'envoie que ce qu'il connaît, et c'est
/// un jeu de drapeaux qui dit lesquels.
struct Attributes {
    std::optional<std::uint64_t> size;
    std::optional<std::uint32_t> uid;
    std::optional<std::uint32_t> gid;
    /// Mode complet, type de fichier compris.
    std::optional<std::uint32_t> permissions;
    /// Secondes depuis l'époque Unix, tronquées sur 32 bits — la précision que porte le fil.
    std::optional<std::uint32_t> accessed;
    std::optional<std::uint32_t> modified;

    friend bool operator==(const Attributes&, const Attributes&) = default;

    [[nodiscard]] std::vector<std::uint8_t> encoded() const;
};

struct Name {
    std::string filename;
    /// Ligne façon `ls -l`, que le serveur fabrique. Termix ne s'en sert pas — les attributs
    /// binaires disent la même chose sans ambiguïté — mais elle est dans le protocole.
    std::string longname;
    Attributes attributes;

    friend bool operator==(const Name&, const Name&) = default;
};

enum class StatusCode : std::uint32_t {
    Ok = 0,
    EndOfFile = 1,
    NoSuchFile = 2,
    PermissionDenied = 3,
    Failure = 4,
    BadMessage = 5,
    NoConnection = 6,
    ConnectionLost = 7,
    Unsupported = 8,
};

[[nodiscard]] std::optional<StatusCode> statusCodeFromRaw(std::uint32_t raw);
[[nodiscard]] bool isSuccess(StatusCode code);
/// Message par défaut quand le serveur n'en fournit pas.
[[nodiscard]] std::string explanation(StatusCode code);

namespace Response {

struct Version {
    std::uint32_t version;
    friend bool operator==(const Version&, const Version&) = default;
};
struct Status {
    std::uint32_t id;
    StatusCode code;
    std::string message;
    friend bool operator==(const Status&, const Status&) = default;
};
struct Handle {
    std::uint32_t id;
    std::vector<std::uint8_t> handle;
    friend bool operator==(const Handle&, const Handle&) = default;
};
struct Data {
    std::uint32_t id;
    std::vector<std::uint8_t> bytes;
    friend bool operator==(const Data&, const Data&) = default;
};
struct Names {
    std::uint32_t id;
    std::vector<Name> entries;
    friend bool operator==(const Names&, const Names&) = default;
};
struct Attrs {
    std::uint32_t id;
    Attributes attributes;
    friend bool operator==(const Attrs&, const Attrs&) = default;
};

/// Une des six réponses que le serveur peut envoyer.
using Any = std::variant<Version, Status, Handle, Data, Names, Attrs>;

}  // namespace Response

struct WireError {
    enum class Kind { Truncated, UnknownKind, Oversized };

    Kind kind;
    std::uint8_t unknownKindValue = 0;
    std::uint32_t oversizedLength = 0;

    friend bool operator==(const WireError&, const WireError&) = default;

    [[nodiscard]] static WireError truncated();
    [[nodiscard]] static WireError unknownKind(std::uint8_t kind);
    [[nodiscard]] static WireError oversized(std::uint32_t length);

    [[nodiscard]] std::string message() const;
};

// MARK: - Requêtes

[[nodiscard]] std::vector<std::uint8_t> initialize();
[[nodiscard]] std::vector<std::uint8_t> path(Kind kind, std::uint32_t id, const std::string& path);
[[nodiscard]] std::vector<std::uint8_t> open(
    std::uint32_t id, const std::string& path, std::uint32_t flags, const Attributes& attributes = Attributes{}
);
[[nodiscard]] std::vector<std::uint8_t> close(std::uint32_t id, const std::vector<std::uint8_t>& handle);
[[nodiscard]] std::vector<std::uint8_t> readdir(std::uint32_t id, const std::vector<std::uint8_t>& handle);
[[nodiscard]] std::vector<std::uint8_t> read(
    std::uint32_t id, const std::vector<std::uint8_t>& handle, std::uint64_t offset, std::uint32_t length
);
[[nodiscard]] std::vector<std::uint8_t> write(
    std::uint32_t id, const std::vector<std::uint8_t>& handle, std::uint64_t offset,
    const std::vector<std::uint8_t>& bytes
);
[[nodiscard]] std::vector<std::uint8_t> mkdir(
    std::uint32_t id, const std::string& path, const Attributes& attributes = Attributes{}
);
[[nodiscard]] std::vector<std::uint8_t> setstat(
    std::uint32_t id, const std::string& path, const Attributes& attributes
);
[[nodiscard]] std::vector<std::uint8_t> rename(std::uint32_t id, const std::string& from, const std::string& to);

// MARK: - Décodage

/// Extrait la première trame complète du tampon, ou `std::nullopt` s'il en manque encore.
///
/// C'est ici que se joue la solidité du flux : un paquet n'arrive pas d'un bloc, et deux paquets
/// arrivent souvent ensemble.
[[nodiscard]] Result<std::optional<std::vector<std::uint8_t>>, WireError> packet(std::vector<std::uint8_t>& buffer);

[[nodiscard]] Result<Response::Any, WireError> response(const std::vector<std::uint8_t>& packet);

// MARK: - Encodage primitif

[[nodiscard]] std::vector<std::uint8_t> encode(std::uint32_t value);
[[nodiscard]] std::vector<std::uint8_t> encode(std::uint64_t value);
/// Chaînes et blobs partagent le même cadre : une longueur puis les octets, sans terminateur.
[[nodiscard]] std::vector<std::uint8_t> encode(const std::vector<std::uint8_t>& bytes);
[[nodiscard]] std::vector<std::uint8_t> encode(const std::string& value);

}  // namespace SFTPWire

}  // namespace termix
