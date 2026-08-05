#include "support/Uuid.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <cstdio>
#include <random>
#include <stdexcept>

namespace termix {
namespace {

std::optional<std::uint8_t> hexNibble(char c) {
    if (c >= '0' && c <= '9') return static_cast<std::uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<std::uint8_t>(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return static_cast<std::uint8_t>(c - 'A' + 10);
    return std::nullopt;
}

/// Un générateur par appel : ces identifiants ne sont ni sur un chemin chaud ni un besoin
/// cryptographique, seulement une clé stable pour des fiches d'hôtes et des cellules de grille.
std::mt19937_64& randomEngine() {
    static thread_local std::mt19937_64 engine{std::random_device{}()};
    return engine;
}

}  // namespace

Uuid Uuid::random() {
    std::uniform_int_distribution<std::uint32_t> byteDist(0, 255);
    std::array<std::uint8_t, 16> bytes{};
    for (auto& byte : bytes) byte = static_cast<std::uint8_t>(byteDist(randomEngine()));

    // Version 4, variante RFC 4122 — mêmes bits que ceux que `Foundation.UUID()` pose.
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3F) | 0x80);

    return Uuid{bytes};
}

std::optional<Uuid> Uuid::parse(std::string_view text) {
    // "8-4-4-4-12" hexadécimal : 32 chiffres et 4 tirets aux positions fixes.
    if (text.size() != 36) return std::nullopt;
    for (const std::size_t position : {8u, 13u, 18u, 23u}) {
        if (text[position] != '-') return std::nullopt;
    }

    std::array<std::uint8_t, 16> bytes{};
    std::size_t byteIndex = 0;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '-') {
            ++i;
            continue;
        }
        const auto high = hexNibble(text[i]);
        const auto low = i + 1 < text.size() ? hexNibble(text[i + 1]) : std::nullopt;
        if (!high || !low || byteIndex >= bytes.size()) return std::nullopt;
        bytes[byteIndex++] = static_cast<std::uint8_t>((*high << 4) | *low);
        i += 2;
    }
    if (byteIndex != bytes.size()) return std::nullopt;

    return Uuid{bytes};
}

std::string Uuid::string() const {
    // "8-4-4-4-12", en majuscules — la forme de `UUID.uuidString`.
    char buffer[37];
    std::snprintf(
        buffer, sizeof(buffer),
        "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
        bytes_[0], bytes_[1], bytes_[2], bytes_[3], bytes_[4], bytes_[5], bytes_[6], bytes_[7],
        bytes_[8], bytes_[9], bytes_[10], bytes_[11], bytes_[12], bytes_[13], bytes_[14],
        bytes_[15]
    );
    return std::string(buffer, 36);
}

void to_json(nlohmann::json& json, const Uuid& id) { json = id.string(); }

void from_json(const nlohmann::json& json, Uuid& id) {
    const auto text = json.get<std::string>();
    const auto parsed = Uuid::parse(text);
    if (!parsed) throw std::invalid_argument("UUID illisible : « " + text + " »");
    id = *parsed;
}

}  // namespace termix
