#pragma once

#include <nlohmann/json.hpp>

#include <optional>

namespace termix {

/// Comme `encodeIfPresent` / `decodeIfPresent` côté Swift : une clé absente pour un champ
/// optionnel vide, jamais une valeur `null` — c'est ainsi que macOS écrit ses propres fichiers, et
/// ce que ses tests figés attendent en lecture.
template <typename T>
void setIfPresent(nlohmann::json& json, const char* key, const std::optional<T>& value) {
    if (value) json[key] = *value;
}

template <typename T>
std::optional<T> getIfPresent(const nlohmann::json& json, const char* key) {
    if (!json.contains(key) || json.at(key).is_null()) return std::nullopt;
    return json.at(key).get<T>();
}

}  // namespace termix
