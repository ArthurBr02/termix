#pragma once

#include "grid/GridLayout.hpp"
#include "support/Result.hpp"
#include "support/Uuid.hpp"

#include <optional>
#include <variant>

namespace termix {

/// Résultat d'une demande de fermeture de cellule.
namespace GridCloseOutcome {

/// Un voisin a absorbé la cellule : elle a disparu de la grille. `absorbedBy` identifie le voisin,
/// à qui revient naturellement le focus.
struct Removed {
    GridLayout layout;
    Uuid absorbedBy;
    friend bool operator==(const Removed&, const Removed&) = default;
};

/// Aucun voisin ne partage exactement l'arête opposée. La géométrie est conservée telle quelle ;
/// c'est à l'appelant de vider la cellule et d'y afficher un lanceur.
struct Vacated {
    friend bool operator==(const Vacated&, const Vacated&) = default;
};

using Outcome = std::variant<Removed, Vacated>;

}  // namespace GridCloseOutcome

/// Toutes les transformations de grille, sous forme de fonctions pures.
///
/// Aucune dépendance d'interface : c'est ce qui permet d'éprouver les invariants en tests unitaires
/// plutôt que de constater les recouvrements à l'écran.
namespace GridEngine {

/// Tolérance sur les sommes de fractions. Les scissions successives divisent des `double` par
/// deux, opération exacte en binaire ; la marge couvre les redimensionnements accumulés.
inline constexpr double epsilon = 1e-9;

/// Vérifie les invariants. À appeler après chaque mutation dans les tests.
[[nodiscard]] Result<void, GridLayoutError> validate(const GridLayout& layout);

struct SplitResult {
    GridLayout layout;
    Uuid newCell;
};

/// Coupe une cellule en deux à parts égales sur l'axe demandé.
///
/// Rend la nouvelle disposition et l'identifiant de la cellule créée, ou `std::nullopt` si la
/// cellule n'appartient pas à la grille.
[[nodiscard]] std::optional<SplitResult> split(
    const GridLayout& layout, const Uuid& cellID, GridAxis axis, Uuid newCellID = Uuid::random()
);

/// Ferme une cellule en la faisant absorber par un voisin partageant exactement l'arête opposée.
///
/// Ordre de préférence : gauche, droite, haut, bas — le même quel que soit l'historique, pour que
/// fermer puis rouvrir donne un résultat prévisible.
[[nodiscard]] GridCloseOutcome::Outcome close(const GridLayout& layout, const Uuid& cellID);

/// Déplace la frontière entre les pistes `boundary - 1` et `boundary`.
///
/// `delta` est une fraction de la surface totale, positive vers la droite (ou vers le bas). Le
/// déplacement est écrêté pour qu'aucune cellule ne passe sous `minimumExtent` : la contrainte
/// s'exprime en fraction, à charge de l'appelant de la dériver de la taille d'une cellule de
/// caractère (≈ 20 colonnes, 4 lignes) et de la taille du conteneur.
[[nodiscard]] GridLayout resize(
    const GridLayout& layout, GridAxis axis, int boundary, double delta, double minimumExtent
);

/// Fusionne les pistes que plus aucune cellule ne délimite.
///
/// Après une fermeture, une frontière peut ne plus servir à personne : deux pistes contiguës n'y
/// sont alors séparées que sur le papier. On les recolle pour que deux grilles d'apparence
/// identique aient la même représentation.
[[nodiscard]] GridLayout canonicalized(const GridLayout& layout);

}  // namespace GridEngine

}  // namespace termix
