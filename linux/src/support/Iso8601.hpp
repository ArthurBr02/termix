#pragma once

#include <ctime>
#include <optional>
#include <string>
#include <string_view>

namespace termix {

/// Dates au format que `JSONEncoder.dateEncodingStrategy = .iso8601` produit côté Swift : seconde
/// entière, fuseau Z, sans fraction. Pas de type `Date`/`Calendar` complet ici — seulement de quoi
/// lire et écrire les quelques champs (`lastConnected`, `lastOpened`, `savedAt`) qui ne font que
/// trier et afficher. Un vrai type date/heure, avec calculs et fuseaux, n'a de sens qu'au moment de
/// porter `CronExpression`, qui en aura réellement besoin.
namespace Iso8601 {

/// `"2023-11-14T22:13:20Z"` à partir de secondes depuis l'époque Unix.
[[nodiscard]] std::string format(std::time_t unixSeconds);

/// `std::nullopt` si le texte n'est pas de cette forme exacte.
[[nodiscard]] std::optional<std::time_t> parse(std::string_view text);

/// Secondes séparant l'époque de référence d'Apple (1ᵉʳ janvier 2001 UTC) de l'époque Unix. Les
/// fichiers du schéma 1 écrivaient leurs dates ainsi ; le schéma 2 passe à l'ISO-8601, mais les
/// anciens fichiers restent lisibles.
inline constexpr std::time_t appleReferenceDateOffset = 978'307'200;

}  // namespace Iso8601

}  // namespace termix
