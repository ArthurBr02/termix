#pragma once

#include "terminal/DangerGuard.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <vector>

namespace termix {

/// Contenu de `preferences.json`.
///
/// Seul le document est porté ici : le magasin (`PreferencesStore` côté Swift, chargement,
/// fusion des règles livrées, sauvegarde) arrive avec le reste de l'interface, en L5.
struct PreferencesDocument {
    static constexpr const char* filename = "preferences.json";
    static constexpr int currentSchemaVersion = 1;

    int schemaVersion = currentSchemaVersion;
    std::vector<DangerRule> dangerRules = DangerRule::builtIn();
    /// Sections repliées de la barre latérale. **Optionnel à dessein** : un champ obligatoire
    /// ajouté après coup rendrait illisibles les fichiers déjà écrits, faute de clé à décoder.
    std::optional<std::vector<std::string>> collapsedSidebarSections;
};

void to_json(nlohmann::json& json, const PreferencesDocument& document);
void from_json(const nlohmann::json& json, PreferencesDocument& document);

}  // namespace termix
