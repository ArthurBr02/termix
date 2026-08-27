#pragma once

#include <optional>
#include <string>

namespace termix {

/// Recherche approximative d'une saisie dans un libellé.
///
/// Type pur, sans dépendance d'interface : c'est ce qui permet d'éprouver le classement, qui est
/// tout l'intérêt d'une palette — trouver la bonne entrée en trois lettres.
namespace FuzzyMatch {

/// Score de correspondance, `std::nullopt` quand la saisie n'est pas une sous-suite du libellé.
///
/// Une saisie vide correspond à tout, avec un score nul : la palette montre alors sa liste dans son
/// ordre naturel.
std::optional<int> score(const std::string& query, const std::string& candidate);

}  // namespace FuzzyMatch

}  // namespace termix
