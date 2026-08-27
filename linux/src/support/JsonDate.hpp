#pragma once

#include "support/Iso8601.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <stdexcept>
#include <string>

namespace termix {

/// Lit un champ date optionnel, tolérant à l'ancienne forme numérique (schéma 1, secondes depuis
/// l'époque de référence d'Apple) comme à la forme actuelle (ISO-8601). Rend toujours une chaîne
/// ISO-8601 normalisée : un fichier de schéma 1 relu puis réenregistré migre de lui-même, sans
/// intervention — même comportement que le décodeur tolérant de `JSONStore` côté Swift.
inline std::optional<std::string> readOptionalDate(const nlohmann::json& json, const char* key) {
    if (!json.contains(key) || json.at(key).is_null()) return std::nullopt;
    const auto& value = json.at(key);

    if (value.is_string()) {
        const auto text = value.get<std::string>();
        const auto parsed = Iso8601::parse(text);
        if (!parsed) throw std::invalid_argument("date ISO-8601 illisible : « " + text + " »");
        return Iso8601::format(*parsed);
    }
    if (value.is_number()) {
        const auto unixSeconds = static_cast<std::time_t>(value.get<double>() + Iso8601::appleReferenceDateOffset);
        return Iso8601::format(unixSeconds);
    }
    throw std::invalid_argument(std::string("champ date de type inattendu pour « ") + key + " »");
}

/// Comme `readOptionalDate`, pour un champ date obligatoire.
inline std::string readDate(const nlohmann::json& json, const char* key) {
    if (auto value = readOptionalDate(json, key)) return *value;
    throw std::invalid_argument(std::string("champ date manquant : « ") + key + " »");
}

}  // namespace termix
