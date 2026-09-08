#include "support/PreferencesStore.hpp"

#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace termix {

void to_json(nlohmann::json& json, const PreferencesDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"dangerRules", document.dangerRules},
    };
    setIfPresent(json, "collapsedSidebarSections", document.collapsedSidebarSections);
    setIfPresent(json, "optionAsMeta", document.optionAsMeta);
}

void from_json(const nlohmann::json& json, PreferencesDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.dangerRules = json.at("dangerRules").get<std::vector<DangerRule>>();
    document.collapsedSidebarSections =
        getIfPresent<std::vector<std::string>>(json, "collapsedSidebarSections");
    document.optionAsMeta = getIfPresent<bool>(json, "optionAsMeta");
}

PreferencesStore::PreferencesStore(JsonStore store) : store_(std::move(store)) {}

void PreferencesStore::load() {
    if (hasLoaded_) return;
    hasLoaded_ = true;

    const auto result = store_.load<PreferencesDocument>();
    if (!result.ok()) {
        // Un fichier illisible ne doit pas empêcher l'app de servir de terminal : on garde les
        // valeurs par défaut, on signale, et surtout on ne réécrit jamais par-dessus.
        lastError_ = result.error().message();
        return;
    }
    if (result.value()) document_ = *result.value();
    lastError_.reset();
}

bool PreferencesStore::isSectionCollapsed(const std::string& identifier) const {
    if (!document_.collapsedSidebarSections) return false;
    const auto& sections = *document_.collapsedSidebarSections;
    return std::find(sections.begin(), sections.end(), identifier) != sections.end();
}

void PreferencesStore::setSectionCollapsed(const std::string& identifier, bool collapsed) {
    auto sections = document_.collapsedSidebarSections.value_or(std::vector<std::string>{});
    const auto it = std::find(sections.begin(), sections.end(), identifier);

    if (collapsed && it == sections.end()) {
        sections.push_back(identifier);
    } else if (!collapsed && it != sections.end()) {
        sections.erase(it);
    } else {
        return;
    }

    document_.collapsedSidebarSections = std::move(sections);
    persist();
}

void PreferencesStore::setOptionAsMeta(bool enabled) {
    if (optionAsMeta() == enabled) return;
    document_.optionAsMeta = enabled;
    persist();
}

void PreferencesStore::persist() {
    const auto result = store_.save(document_);
    lastError_ = result.ok() ? std::nullopt : std::make_optional(result.error().message());
}

}  // namespace termix
