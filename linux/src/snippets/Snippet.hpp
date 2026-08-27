#pragma once

#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Une commande gardée sous la main, avec ses trous à remplir.
struct Snippet {
    Uuid id = Uuid::random();
    std::string name;
    /// Corps de la commande, `{{variable}}` compris.
    std::string body;
    std::optional<std::string> note;
    /// Faux : la commande est déposée au prompt sans être validée. Le défaut, parce qu'un snippet
    /// se relit avant de partir — surtout quand il vise plusieurs machines.
    bool sendsImmediately = false;

    friend bool operator==(const Snippet&, const Snippet&) = default;
};

void to_json(nlohmann::json& json, const Snippet& snippet);
void from_json(const nlohmann::json& json, Snippet& snippet);

/// Document `snippets.json`.
struct SnippetsDocument {
    static constexpr const char* filename = "snippets.json";
    static constexpr int currentSchemaVersion = 1;

    int schemaVersion = currentSchemaVersion;
    std::vector<Snippet> snippets;
};

void to_json(nlohmann::json& json, const SnippetsDocument& document);
void from_json(const nlohmann::json& json, SnippetsDocument& document);

}  // namespace termix
