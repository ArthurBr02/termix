#pragma once

#include <string>
#include <string_view>

namespace termix {

/// Ordre « naturel » d'affichage : celui qu'attend un œil humain dans une liste.
///
/// Contrepartie de `localizedStandardCompare` côté Swift, qui est la seule chose que Foundation
/// apporte gratuitement et que la bibliothèque standard C++ n'a pas. Trois propriétés :
///
/// - **Casse ignorée** : `Acme` et `acme` se rangent ensemble plutôt que les capitales d'abord.
/// - **Chiffres comparés comme des nombres** : `srv2` avant `srv10`, pas l'inverse.
/// - **Accents repliés** : `Éole` se range à sa place, entre `Enzo` et `Fabien`.
///
/// Quand ces trois règles laissent deux libellés à égalité — `Acme` et `acme`, `srv007` et `srv7` —
/// les octets bruts les départagent. Sans ce second temps l'ordre ne serait pas total, et `sort`
/// rendrait un résultat dépendant de l'ordre d'entrée.
///
/// Limite assumée : le repli d'accents couvre le supplément Latin-1, pas l'Unicode entier. Une
/// vraie collation demanderait ICU ou `QCollator`, et ces magasins doivent rester sans Qt pour que
/// leurs suites jumelles les atteignent.
namespace NaturalOrder {

/// -1, 0 ou 1, comme `strcmp`.
[[nodiscard]] int compare(std::string_view left, std::string_view right);

[[nodiscard]] inline bool less(std::string_view left, std::string_view right) {
    return compare(left, right) < 0;
}

}  // namespace NaturalOrder

}  // namespace termix
