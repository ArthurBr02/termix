#include "terminal/Osc7Parser.hpp"

#include <cstdint>
#include <initializer_list>

namespace termix {
namespace {

std::uint8_t asciiLowercased(std::uint8_t byte) {
    return (byte >= 'A' && byte <= 'Z') ? static_cast<std::uint8_t>(byte + 32) : byte;
}

std::optional<std::uint8_t> hexValue(std::uint8_t byte) {
    if (byte >= '0' && byte <= '9') return static_cast<std::uint8_t>(byte - '0');
    if (byte >= 'a' && byte <= 'f') return static_cast<std::uint8_t>(byte - 'a' + 10);
    if (byte >= 'A' && byte <= 'F') return static_cast<std::uint8_t>(byte - 'A' + 10);
    return std::nullopt;
}

/// Retire BEL, ST 8 bits, `ESC \` et les blancs de fin, au cas où l'appelant transmette la séquence
/// complète plutôt que la seule charge utile.
void stripTerminators(std::string_view& bytes) {
    while (!bytes.empty()) {
        const auto last = static_cast<std::uint8_t>(bytes.back());
        if (last == 0x07 || last == 0x9C || last == 0x1B || last == 0x0A || last == 0x0D ||
            last == 0x20 || last == 0x09) {
            bytes.remove_suffix(1);
        } else if (last == '\\' && bytes.size() >= 2 &&
                   static_cast<std::uint8_t>(bytes[bytes.size() - 2]) == 0x1B) {
            bytes.remove_suffix(2);
        } else {
            return;
        }
    }
}

/// Accepte indifféremment `file://…` et `7;file://…`, les deux formes circulant selon qu'on lise
/// une propriété du terminal ou un gestionnaire OSC brut.
void stripCommandPrefix(std::string_view& bytes) {
    constexpr std::string_view prefix = "7;";
    if (bytes.size() > prefix.size() && bytes.substr(0, prefix.size()) == prefix) {
        bytes.remove_prefix(prefix.size());
    }
}

bool dropSchemePrefix(std::string_view& bytes) {
    constexpr std::string_view scheme = "file://";
    if (bytes.size() <= scheme.size()) return false;
    for (std::size_t i = 0; i < scheme.size(); ++i) {
        if (asciiLowercased(static_cast<std::uint8_t>(bytes[i])) !=
            static_cast<std::uint8_t>(scheme[i])) {
            return false;
        }
    }
    bytes.remove_prefix(scheme.size());
    return true;
}

/// Swift rendait `nil` sur une séquence UTF-8 invalide, via `String(bytes:encoding:)`. `std::string`
/// accepterait n'importe quels octets : la validation doit donc être explicite, sinon un chemin
/// tronqué au milieu d'un caractère passerait pour valide.
bool isValidUTF8(std::string_view text) {
    std::size_t index = 0;
    while (index < text.size()) {
        const auto lead = static_cast<std::uint8_t>(text[index]);
        std::size_t length = 0;
        std::uint32_t code = 0;

        if (lead < 0x80) {
            index += 1;
            continue;
        } else if ((lead & 0xE0) == 0xC0) {
            length = 2;
            code = lead & 0x1Fu;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
            code = lead & 0x0Fu;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            code = lead & 0x07u;
        } else {
            return false;
        }

        if (index + length > text.size()) return false;
        for (std::size_t i = 1; i < length; ++i) {
            const auto continuation = static_cast<std::uint8_t>(text[index + i]);
            if ((continuation & 0xC0) != 0x80) return false;
            code = (code << 6) | (continuation & 0x3Fu);
        }

        // Formes trop longues, substituts UTF-16 et dépassements : autant de séquences qu'un
        // décodeur laxiste accepterait en produisant un caractère qui n'a pas été émis.
        if (length == 2 && code < 0x80) return false;
        if (length == 3 && code < 0x800) return false;
        if (length == 4 && code < 0x10000) return false;
        if (code > 0x10FFFF) return false;
        if (code >= 0xD800 && code <= 0xDFFF) return false;

        index += length;
    }
    return true;
}

/// Décode les échappements `%XX` puis vérifie que le résultat est de l'UTF-8.
///
/// `rejecting` liste les octets dont la forme échappée est refusée. On s'en sert pour `/` : un
/// `%2F` dans un chemin décrirait un composant contenant une barre oblique, ce qu'aucun nom de
/// fichier POSIX ne peut faire. C'est le signe d'un émetteur cassé, et le décoder silencieusement
/// produirait un chemin plausible mais faux.
std::optional<std::string> percentDecode(std::string_view bytes,
                                         std::initializer_list<std::uint8_t> rejecting = {}) {
    std::string out;
    out.reserve(bytes.size());

    std::size_t index = 0;
    while (index < bytes.size()) {
        const auto byte = static_cast<std::uint8_t>(bytes[index]);
        if (byte != '%') {
            out.push_back(static_cast<char>(byte));
            index += 1;
            continue;
        }
        // Une séquence tronquée en fin de charge utile (`%A`, `%`) invalide le tout.
        if (index + 2 >= bytes.size()) return std::nullopt;
        const auto high = hexValue(static_cast<std::uint8_t>(bytes[index + 1]));
        const auto low = hexValue(static_cast<std::uint8_t>(bytes[index + 2]));
        if (!high || !low) return std::nullopt;

        const auto decoded = static_cast<std::uint8_t>((*high << 4) | *low);
        for (const auto refused : rejecting) {
            if (decoded == refused) return std::nullopt;
        }
        out.push_back(static_cast<char>(decoded));
        index += 3;
    }

    if (!isValidUTF8(out)) return std::nullopt;
    return out;
}

}  // namespace

std::optional<HostDirectory> Osc7Parser::parse(std::string_view payload) {
    std::string_view bytes = payload;
    stripTerminators(bytes);
    stripCommandPrefix(bytes);
    if (!dropSchemePrefix(bytes)) return std::nullopt;

    // L'autorité court jusqu'à la première barre oblique ; celle-ci appartient au chemin.
    const auto slash = bytes.find('/');
    if (slash == std::string_view::npos) return std::nullopt;

    const auto host = percentDecode(bytes.substr(0, slash));
    const auto path = percentDecode(bytes.substr(slash), {'/'});
    if (!host || !path) return std::nullopt;
    if (path->empty() || path->front() != '/') return std::nullopt;
    if (path->find('\0') != std::string::npos) return std::nullopt;

    return HostDirectory{*host, *path};
}

}  // namespace termix
