#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace termix {

/// Base64 standard (RFC 4648, avec `=`), la forme que produit `Data.base64EncodedString()` côté
/// Swift pour `CronHistoryEntry.content`.
[[nodiscard]] std::string base64Encode(std::span<const uint8_t> data);

/// `std::nullopt` si le texte n'est pas un base64 valide (longueur, alphabet, remplissage).
[[nodiscard]] std::optional<std::vector<uint8_t>> base64Decode(std::string_view text);

}  // namespace termix
