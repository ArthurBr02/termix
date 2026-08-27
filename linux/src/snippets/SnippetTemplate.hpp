#pragma once

#include <map>
#include <string>
#include <vector>

namespace termix {

/// Les trous d'un snippet, et de quoi les boucher.
///
/// Type pur : c'est du texte vers du texte, sans magasin ni interface. Le repérage travaille en
/// octets, pas en caractères : `{{`, `}}` et les blancs à ignorer sont tous des octets ASCII, qui
/// n'apparaissent jamais comme octet de continuation d'une séquence UTF-8 multioctet — le
/// découpage reste donc correct même quand le corps ou les valeurs portent des accents.
namespace SnippetTemplate {

/// Noms des variables, dans l'ordre d'apparition et sans doublon — c'est l'ordre des champs de la
/// feuille de saisie.
std::vector<std::string> variables(const std::string& body);

/// Remplace chaque `{{variable}}` par sa valeur.
///
/// Une seule passe, jamais récursive : une valeur saisie qui contiendrait elle-même `{{autre}}`
/// doit finir dans la commande telle quelle, pas être réinterprétée. Une variable sans valeur est
/// laissée visible plutôt que remplacée par du vide — un `rm -rf {{chemin}}` devenu `rm -rf `
/// serait bien pire que la commande qui échoue.
std::string render(const std::string& body, const std::map<std::string, std::string>& values);

}  // namespace SnippetTemplate

}  // namespace termix
