#include "snippets/Snippet.hpp"

#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

namespace termix {

void to_json(nlohmann::json& json, const Snippet& snippet) {
    json = nlohmann::json{
        {"id", snippet.id},
        {"name", snippet.name},
        {"body", snippet.body},
        {"sendsImmediately", snippet.sendsImmediately},
    };
    setIfPresent(json, "note", snippet.note);
}

void from_json(const nlohmann::json& json, Snippet& snippet) {
    snippet.id = json.at("id").get<Uuid>();
    snippet.name = json.at("name").get<std::string>();
    snippet.body = json.at("body").get<std::string>();
    snippet.sendsImmediately = json.value("sendsImmediately", false);
    snippet.note = getIfPresent<std::string>(json, "note");
}

void to_json(nlohmann::json& json, const SnippetsDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"snippets", document.snippets},
    };
}

void from_json(const nlohmann::json& json, SnippetsDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.snippets = json.at("snippets").get<std::vector<Snippet>>();
}

}  // namespace termix
