#pragma once

#include "support/Uuid.hpp"

#include <cstdint>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

namespace termix {

/// Une version d'un fichier, telle qu'elle était **avant** que Termix l'écrase.
///
/// Seul le document est porté ici : le magasin (`CronHistoryStore` côté Swift, limite de versions
/// par branche, purge) arrive avec le planificateur, en L5.
struct CronHistoryEntry {
    Uuid id = Uuid::random();
    Uuid hostID;
    std::string hostName;
    std::string branchID;
    std::string branchTitle;
    std::string savedAt;  // ISO-8601, cf. la règle du CLAUDE.md racine.
    /// Contenu d'origine, octet pour octet. Encodé en base64 dans le JSON, comme `Data` côté Swift.
    std::vector<uint8_t> content;

    friend bool operator==(const CronHistoryEntry&, const CronHistoryEntry&) = default;
};

void to_json(nlohmann::json& json, const CronHistoryEntry& entry);
void from_json(const nlohmann::json& json, CronHistoryEntry& entry);

/// Document `cron-history.json`.
struct CronHistoryDocument {
    static constexpr const char* filename = "cron-history.json";
    /// 2 : `savedAt` en ISO-8601 plutôt qu'en nombre.
    static constexpr int currentSchemaVersion = 2;

    int schemaVersion = currentSchemaVersion;
    std::vector<CronHistoryEntry> entries;
};

void to_json(nlohmann::json& json, const CronHistoryDocument& document);
void from_json(const nlohmann::json& json, CronHistoryDocument& document);

}  // namespace termix
