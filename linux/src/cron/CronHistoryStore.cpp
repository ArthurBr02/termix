#include "cron/CronHistoryStore.hpp"

#include "support/Base64.hpp"
#include "support/JsonDate.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>

namespace termix {

void to_json(nlohmann::json& json, const CronHistoryEntry& entry) {
    json = nlohmann::json{
        {"id", entry.id},
        {"hostID", entry.hostID},
        {"hostName", entry.hostName},
        {"branchID", entry.branchID},
        {"branchTitle", entry.branchTitle},
        {"savedAt", entry.savedAt},
        {"content", base64Encode(entry.content)},
    };
}

void from_json(const nlohmann::json& json, CronHistoryEntry& entry) {
    entry.id = json.at("id").get<Uuid>();
    entry.hostID = json.at("hostID").get<Uuid>();
    entry.hostName = json.at("hostName").get<std::string>();
    entry.branchID = json.at("branchID").get<std::string>();
    entry.branchTitle = json.at("branchTitle").get<std::string>();
    entry.savedAt = readDate(json, "savedAt");
    auto content = base64Decode(json.at("content").get<std::string>());
    if (!content) throw std::invalid_argument("contenu en base64 illisible");
    entry.content = std::move(*content);
}

void to_json(nlohmann::json& json, const CronHistoryDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"entries", document.entries},
    };
}

void from_json(const nlohmann::json& json, CronHistoryDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.entries = json.at("entries").get<std::vector<CronHistoryEntry>>();
}

}  // namespace termix
