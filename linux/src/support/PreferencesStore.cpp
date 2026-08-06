#include "support/PreferencesStore.hpp"

#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

namespace termix {

void to_json(nlohmann::json& json, const PreferencesDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"dangerRules", document.dangerRules},
    };
    setIfPresent(json, "collapsedSidebarSections", document.collapsedSidebarSections);
}

void from_json(const nlohmann::json& json, PreferencesDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.dangerRules = json.at("dangerRules").get<std::vector<DangerRule>>();
    document.collapsedSidebarSections =
        getIfPresent<std::vector<std::string>>(json, "collapsedSidebarSections");
}

}  // namespace termix
