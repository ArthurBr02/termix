#pragma once

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace termix {

/// Un UUID (RFC 4122), tel que `Foundation.UUID` le représente côté Swift.
///
/// Sérialisé en majuscules — c'est la forme que produit `UUID.uuidString`, et les fichiers JSON
/// doivent voyager d'une implémentation à l'autre octet pour octet. La lecture, elle, est
/// insensible à la casse, comme `UUID(uuidString:)`.
class Uuid {
public:
    Uuid() : bytes_{} {}

    /// Un UUID v4 aléatoire.
    [[nodiscard]] static Uuid random();

    /// `nullopt` si le texte n'est pas de la forme `8-4-4-4-12` en hexadécimal.
    [[nodiscard]] static std::optional<Uuid> parse(std::string_view text);

    [[nodiscard]] std::string string() const;

    friend bool operator==(const Uuid&, const Uuid&) = default;
    friend auto operator<=>(const Uuid&, const Uuid&) = default;

private:
    explicit Uuid(std::array<std::uint8_t, 16> bytes) : bytes_(bytes) {}

    std::array<std::uint8_t, 16> bytes_;
};

/// Trouvées par ADL : c'est ce qui permet à nlohmann/json de (dé)sérialiser `Uuid` comme n'importe
/// quel autre type, sans conversion explicite au point d'appel.
void to_json(nlohmann::json& json, const Uuid& id);
void from_json(const nlohmann::json& json, Uuid& id);

}  // namespace termix

template <>
struct std::hash<termix::Uuid> {
    std::size_t operator()(const termix::Uuid& id) const noexcept {
        return std::hash<std::string>{}(id.string());
    }
};
