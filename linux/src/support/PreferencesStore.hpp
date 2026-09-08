#pragma once

#include "support/JsonStore.hpp"
#include "terminal/DangerGuard.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Contenu de `preferences.json`.
struct PreferencesDocument {
    static constexpr const char* filename = "preferences.json";
    static constexpr int currentSchemaVersion = 1;

    int schemaVersion = currentSchemaVersion;
    std::vector<DangerRule> dangerRules = DangerRule::builtIn();
    /// Sections repliées de la barre latérale. **Optionnel à dessein** : un champ obligatoire
    /// ajouté après coup rendrait illisibles les fichiers déjà écrits, faute de clé à décoder.
    std::optional<std::vector<std::string>> collapsedSidebarSections;
    /// Optionnel, comme au-dessus : absent des fichiers écrits avant que le réglage existe.
    std::optional<bool> optionAsMeta;
};

void to_json(nlohmann::json& json, const PreferencesDocument& document);
void from_json(const nlohmann::json& json, PreferencesDocument& document);

/// Les préférences de l'application.
///
/// Porté ici parce que la barre latérale en a besoin dès L3 pour retenir ses sections repliées ; le
/// reste (règles de `DangerGuard`, apparence du terminal) le rejoindra en L5.
class PreferencesStore {
public:
    explicit PreferencesStore(JsonStore store = JsonStore());

    void load();

    [[nodiscard]] const PreferencesDocument& document() const { return document_; }
    [[nodiscard]] const std::optional<std::string>& lastError() const { return lastError_; }

    [[nodiscard]] bool isSectionCollapsed(const std::string& identifier) const;
    void setSectionCollapsed(const std::string& identifier, bool collapsed);

    /// Vrai quand Alt préfixe la frappe d'un ESC, comme la touche Meta des terminaux d'antan. Faux
    /// laisse le caractère composé par la disposition clavier partir seul.
    [[nodiscard]] bool optionAsMeta() const { return document_.optionAsMeta.value_or(true); }
    void setOptionAsMeta(bool enabled);

private:
    void persist();

    JsonStore store_;
    PreferencesDocument document_;
    std::optional<std::string> lastError_;
    bool hasLoaded_ = false;
};

}  // namespace termix
