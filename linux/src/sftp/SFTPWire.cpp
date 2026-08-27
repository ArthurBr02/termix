#include "sftp/SFTPWire.hpp"

#include <algorithm>

namespace termix {
namespace SFTPWire {

std::optional<Kind> kindFromRaw(std::uint8_t raw) {
    switch (raw) {
    case 1: return Kind::Initialize;
    case 2: return Kind::Version;
    case 3: return Kind::Open;
    case 4: return Kind::Close;
    case 5: return Kind::Read;
    case 6: return Kind::Write;
    case 7: return Kind::Lstat;
    case 9: return Kind::Setstat;
    case 11: return Kind::Opendir;
    case 12: return Kind::Readdir;
    case 13: return Kind::Remove;
    case 14: return Kind::Mkdir;
    case 15: return Kind::Rmdir;
    case 16: return Kind::Realpath;
    case 17: return Kind::Stat;
    case 18: return Kind::Rename;
    case 101: return Kind::Status;
    case 102: return Kind::Handle;
    case 103: return Kind::Data;
    case 104: return Kind::Name;
    case 105: return Kind::Attributes;
    default: return std::nullopt;
    }
}

std::optional<StatusCode> statusCodeFromRaw(std::uint32_t raw) {
    switch (raw) {
    case 0: return StatusCode::Ok;
    case 1: return StatusCode::EndOfFile;
    case 2: return StatusCode::NoSuchFile;
    case 3: return StatusCode::PermissionDenied;
    case 4: return StatusCode::Failure;
    case 5: return StatusCode::BadMessage;
    case 6: return StatusCode::NoConnection;
    case 7: return StatusCode::ConnectionLost;
    case 8: return StatusCode::Unsupported;
    default: return std::nullopt;
    }
}

bool isSuccess(StatusCode code) { return code == StatusCode::Ok; }

std::string explanation(StatusCode code) {
    switch (code) {
    case StatusCode::Ok: return "succès";
    case StatusCode::EndOfFile: return "fin de fichier";
    case StatusCode::NoSuchFile: return "fichier ou dossier introuvable";
    case StatusCode::PermissionDenied: return "permission refusée";
    case StatusCode::Failure: return "opération refusée par le serveur";
    case StatusCode::BadMessage: return "message mal formé";
    case StatusCode::NoConnection: return "pas de connexion";
    case StatusCode::ConnectionLost: return "connexion perdue";
    case StatusCode::Unsupported: return "opération non prise en charge par ce serveur";
    }
    return {};
}

WireError WireError::truncated() { return WireError{Kind::Truncated, 0, 0}; }
WireError WireError::unknownKind(std::uint8_t kind) { return WireError{Kind::UnknownKind, kind, 0}; }
WireError WireError::oversized(std::uint32_t length) { return WireError{Kind::Oversized, 0, length}; }

std::string WireError::message() const {
    switch (kind) {
    case Kind::Truncated: return "paquet SFTP tronqué";
    case Kind::UnknownKind: return "type de paquet SFTP inconnu (" + std::to_string(unknownKindValue) + ")";
    case Kind::Oversized: return "longueur de paquet SFTP aberrante (" + std::to_string(oversizedLength) + ")";
    }
    return {};
}

// MARK: - Encodage primitif

std::vector<std::uint8_t> encode(std::uint32_t value) {
    return {
        static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16),
        static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value),
    };
}

std::vector<std::uint8_t> encode(std::uint64_t value) {
    auto high = encode(static_cast<std::uint32_t>(value >> 32));
    auto low = encode(static_cast<std::uint32_t>(value));
    high.insert(high.end(), low.begin(), low.end());
    return high;
}

std::vector<std::uint8_t> encode(const std::vector<std::uint8_t>& bytes) {
    auto out = encode(static_cast<std::uint32_t>(bytes.size()));
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
}

std::vector<std::uint8_t> encode(const std::string& value) {
    return encode(std::vector<std::uint8_t>(value.begin(), value.end()));
}

namespace {

std::vector<std::uint8_t> frame(Kind kind, const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> payload;
    payload.push_back(static_cast<std::uint8_t>(kind));
    payload.insert(payload.end(), body.begin(), body.end());

    auto out = encode(static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<std::uint8_t> concat(std::initializer_list<std::vector<std::uint8_t>> parts) {
    std::vector<std::uint8_t> out;
    for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
    return out;
}

}  // namespace

std::vector<std::uint8_t> Attributes::encoded() const {
    std::uint32_t flags = 0;
    std::vector<std::uint8_t> body;

    if (size) {
        flags |= 0x1;
        const auto encoded = encode(*size);
        body.insert(body.end(), encoded.begin(), encoded.end());
    }
    if (uid && gid) {
        flags |= 0x2;
        auto u = encode(*uid);
        auto g = encode(*gid);
        body.insert(body.end(), u.begin(), u.end());
        body.insert(body.end(), g.begin(), g.end());
    }
    if (permissions) {
        flags |= 0x4;
        const auto encoded = encode(*permissions);
        body.insert(body.end(), encoded.begin(), encoded.end());
    }
    if (accessed && modified) {
        flags |= 0x8;
        auto a = encode(*accessed);
        auto m = encode(*modified);
        body.insert(body.end(), a.begin(), a.end());
        body.insert(body.end(), m.begin(), m.end());
    }

    auto out = encode(flags);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// MARK: - Requêtes

std::vector<std::uint8_t> initialize() { return frame(Kind::Initialize, encode(version)); }

std::vector<std::uint8_t> path(Kind kind, std::uint32_t id, const std::string& pathValue) {
    return frame(kind, concat({encode(id), encode(pathValue)}));
}

std::vector<std::uint8_t> open(
    std::uint32_t id, const std::string& pathValue, std::uint32_t flags, const Attributes& attributes
) {
    return frame(Kind::Open, concat({encode(id), encode(pathValue), encode(flags), attributes.encoded()}));
}

std::vector<std::uint8_t> close(std::uint32_t id, const std::vector<std::uint8_t>& handle) {
    return frame(Kind::Close, concat({encode(id), encode(handle)}));
}

std::vector<std::uint8_t> readdir(std::uint32_t id, const std::vector<std::uint8_t>& handle) {
    return frame(Kind::Readdir, concat({encode(id), encode(handle)}));
}

std::vector<std::uint8_t> read(
    std::uint32_t id, const std::vector<std::uint8_t>& handle, std::uint64_t offset, std::uint32_t length
) {
    return frame(Kind::Read, concat({encode(id), encode(handle), encode(offset), encode(length)}));
}

std::vector<std::uint8_t> write(
    std::uint32_t id, const std::vector<std::uint8_t>& handle, std::uint64_t offset,
    const std::vector<std::uint8_t>& bytes
) {
    return frame(Kind::Write, concat({encode(id), encode(handle), encode(offset), encode(bytes)}));
}

std::vector<std::uint8_t> mkdir(std::uint32_t id, const std::string& pathValue, const Attributes& attributes) {
    return frame(Kind::Mkdir, concat({encode(id), encode(pathValue), attributes.encoded()}));
}

std::vector<std::uint8_t> setstat(std::uint32_t id, const std::string& pathValue, const Attributes& attributes) {
    return frame(Kind::Setstat, concat({encode(id), encode(pathValue), attributes.encoded()}));
}

std::vector<std::uint8_t> rename(std::uint32_t id, const std::string& from, const std::string& to) {
    return frame(Kind::Rename, concat({encode(id), encode(from), encode(to)}));
}

// MARK: - Décodage

Result<std::optional<std::vector<std::uint8_t>>, WireError> packet(std::vector<std::uint8_t>& buffer) {
    if (buffer.size() < 4) return std::optional<std::vector<std::uint8_t>>{std::nullopt};

    std::uint32_t length = 0;
    for (int i = 0; i < 4; ++i) length = (length << 8) | buffer[static_cast<std::size_t>(i)];
    if (length == 0 || length > maximumPacketLength) return fail(WireError::oversized(length));
    if (buffer.size() < 4 + static_cast<std::size_t>(length)) {
        return std::optional<std::vector<std::uint8_t>>{std::nullopt};
    }

    std::vector<std::uint8_t> packetBytes(buffer.begin() + 4, buffer.begin() + 4 + static_cast<std::ptrdiff_t>(length));
    buffer.erase(buffer.begin(), buffer.begin() + 4 + static_cast<std::ptrdiff_t>(length));
    return std::optional<std::vector<std::uint8_t>>{std::move(packetBytes)};
}

namespace {

/// Lecteur bas niveau : décale un curseur dans le tampon, renvoie `std::nullopt` sur toute
/// tentative de lire au-delà de la fin plutôt que de faire fuiter une lecture hors bornes.
struct Reader {
    const std::vector<std::uint8_t>& bytes;
    std::size_t offset = 0;

    std::optional<std::uint8_t> byte() {
        if (offset >= bytes.size()) return std::nullopt;
        return bytes[offset++];
    }

    std::optional<std::uint32_t> integer() {
        if (offset + 4 > bytes.size()) return std::nullopt;
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) value = (value << 8) | bytes[offset + static_cast<std::size_t>(i)];
        offset += 4;
        return value;
    }

    std::optional<std::uint64_t> longInteger() {
        const auto high = integer();
        const auto low = integer();
        if (!high || !low) return std::nullopt;
        return (static_cast<std::uint64_t>(*high) << 32) | static_cast<std::uint64_t>(*low);
    }

    std::optional<std::vector<std::uint8_t>> take(std::size_t count) {
        if (offset + count > bytes.size()) return std::nullopt;
        std::vector<std::uint8_t> out(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                                       bytes.begin() + static_cast<std::ptrdiff_t>(offset + count));
        offset += count;
        return out;
    }

    std::optional<std::vector<std::uint8_t>> blob() {
        const auto length = integer();
        if (!length) return std::nullopt;
        return take(*length);
    }

    std::optional<std::string> string() {
        const auto raw = blob();
        if (!raw) return std::nullopt;
        return std::string(raw->begin(), raw->end());
    }

    std::optional<Attributes> attributes() {
        const auto flags = integer();
        if (!flags) return std::nullopt;
        Attributes result;

        if (*flags & 0x1) {
            const auto size = longInteger();
            if (!size) return std::nullopt;
            result.size = size;
        }
        if (*flags & 0x2) {
            const auto uid = integer();
            const auto gid = integer();
            if (!uid || !gid) return std::nullopt;
            result.uid = uid;
            result.gid = gid;
        }
        if (*flags & 0x4) {
            const auto permissions = integer();
            if (!permissions) return std::nullopt;
            result.permissions = permissions;
        }
        if (*flags & 0x8) {
            const auto accessed = integer();
            const auto modified = integer();
            if (!accessed || !modified) return std::nullopt;
            result.accessed = accessed;
            result.modified = modified;
        }
        if (*flags & 0x8000'0000) {
            const auto count = integer();
            if (!count) return std::nullopt;
            for (std::uint32_t i = 0; i < *count; ++i) {
                if (!blob() || !blob()) return std::nullopt;
            }
        }
        return result;
    }
};

}  // namespace

Result<Response::Any, WireError> response(const std::vector<std::uint8_t>& packetBytes) {
    Reader reader{packetBytes};
    const auto raw = reader.byte();
    const auto kind = raw ? kindFromRaw(*raw) : std::nullopt;
    if (!raw || !kind) return fail(WireError::unknownKind(packetBytes.empty() ? 0 : packetBytes.front()));

    switch (*kind) {
    case Kind::Version: {
        const auto version = reader.integer();
        if (!version) return fail(WireError::truncated());
        return Response::Any{Response::Version{*version}};
    }
    case Kind::Status: {
        const auto id = reader.integer();
        const auto code = reader.integer();
        if (!id || !code) return fail(WireError::truncated());
        // Le message et la langue peuvent manquer : certains serveurs s'arrêtent au code.
        const auto message = reader.string();
        return Response::Any{
            Response::Status{*id, statusCodeFromRaw(*code).value_or(StatusCode::Failure), message.value_or("")}
        };
    }
    case Kind::Handle: {
        const auto id = reader.integer();
        const auto handle = reader.blob();
        if (!id || !handle) return fail(WireError::truncated());
        return Response::Any{Response::Handle{*id, *handle}};
    }
    case Kind::Data: {
        const auto id = reader.integer();
        const auto bytes = reader.blob();
        if (!id || !bytes) return fail(WireError::truncated());
        return Response::Any{Response::Data{*id, *bytes}};
    }
    case Kind::Name: {
        const auto id = reader.integer();
        const auto count = reader.integer();
        if (!id || !count) return fail(WireError::truncated());
        std::vector<Name> entries;
        for (std::uint32_t i = 0; i < *count; ++i) {
            auto filename = reader.string();
            auto longname = reader.string();
            auto attributes = reader.attributes();
            if (!filename || !longname || !attributes) return fail(WireError::truncated());
            entries.push_back(Name{*filename, *longname, *attributes});
        }
        return Response::Any{Response::Names{*id, std::move(entries)}};
    }
    case Kind::Attributes: {
        const auto id = reader.integer();
        const auto attributes = reader.attributes();
        if (!id || !attributes) return fail(WireError::truncated());
        return Response::Any{Response::Attrs{*id, *attributes}};
    }
    default:
        return fail(WireError::unknownKind(*raw));
    }
}

}  // namespace SFTPWire
}  // namespace termix
