#include "support/ConfigArchive.hpp"

#include "support/JsonDate.hpp"
#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

namespace termix {

// MARK: - ArchiveError

ArchiveError ArchiveError::notAnArchive() { return ArchiveError{Kind::NotAnArchive, "", 0, 0, ""}; }

ArchiveError ArchiveError::schemaTooRecent(int found, int supported) {
    return ArchiveError{Kind::SchemaTooRecent, "", found, supported, ""};
}

ArchiveError ArchiveError::documentTooRecent(std::string filename, int found, int supported) {
    return ArchiveError{Kind::DocumentTooRecent, std::move(filename), found, supported, ""};
}

ArchiveError ArchiveError::unreadable(std::string reason) {
    return ArchiveError{Kind::Unreadable, "", 0, 0, std::move(reason)};
}

std::string ArchiveError::message() const {
    switch (kind) {
        case Kind::NotAnArchive:
            return "Ce fichier n'est pas un export de configuration Termix.";
        case Kind::SchemaTooRecent:
            return "Cet export a été écrit par une version plus récente de Termix (schéma " +
                   std::to_string(found) + ", cette version en gère " + std::to_string(supported) +
                   "). Rien n'a été importé.";
        case Kind::DocumentTooRecent:
            return "La section « " + filename + " » de cet export vient d'une version plus récente de "
                   "Termix (schéma " + std::to_string(found) + ", cette version en gère " +
                   std::to_string(supported) + "). Rien n'a été importé.";
        case Kind::Unreadable:
            return "Export illisible : " + reason;
    }
    return {};
}

namespace {

template <typename T>
std::optional<ArchiveError> checkSchema(const std::optional<T>& document) {
    if (!document || document->schemaVersion <= T::currentSchemaVersion) return std::nullopt;
    return ArchiveError::documentTooRecent(T::filename, document->schemaVersion, T::currentSchemaVersion);
}

template <typename T>
void appendSummaryLine(
    std::vector<ConfigArchive::Summary::Line>& lines, std::string label, const std::vector<T>* before,
    const std::vector<T>* after, ConfigArchive::ImportMode mode
) {
    if (!after) return;
    std::set<Uuid> existing;
    if (before)
        for (const auto& item : *before) existing.insert(item.id);
    std::set<Uuid> incoming;
    for (const auto& item : *after) incoming.insert(item.id);

    int added = 0, updated = 0, removed = 0;
    for (const auto& id : incoming) {
        if (existing.contains(id)) {
            ++updated;
        } else {
            ++added;
        }
    }
    if (mode == ConfigArchive::ImportMode::replace) {
        for (const auto& id : existing) {
            if (!incoming.contains(id)) ++removed;
        }
    }
    lines.push_back({std::move(label), added, updated, removed});
}

}  // namespace

// MARK: - Documents

std::optional<ArchiveError> ConfigArchive::Documents::validate() const {
    if (auto error = checkSchema(hosts)) return error;
    if (auto error = checkSchema(snippets)) return error;
    if (auto error = checkSchema(layouts)) return error;
    if (auto error = checkSchema(workspaces)) return error;
    if (auto error = checkSchema(preferences)) return error;
    if (auto error = checkSchema(cronHistory)) return error;
    return std::nullopt;
}

// MARK: - Codage

std::string ConfigArchive::encoded() const {
    const nlohmann::json json = *this;
    return json.dump(2);
}

Result<ConfigArchive, ArchiveError> decodeConfigArchive(const std::string& text) {
    nlohmann::json parsed;
    bool validJson = true;
    try {
        parsed = nlohmann::json::parse(text);
    } catch (const std::exception&) {
        validJson = false;
    }

    ConfigArchive archive;
    try {
        if (!validJson) throw std::invalid_argument("JSON illisible");
        archive = parsed.get<ConfigArchive>();
    } catch (const std::exception& error) {
        if (!validJson) return fail(ArchiveError::unreadable(error.what()));
        return fail(ArchiveError::notAnArchive());
    }

    if (archive.schemaVersion > ConfigArchive::currentSchemaVersion) {
        return fail(ArchiveError::schemaTooRecent(archive.schemaVersion, ConfigArchive::currentSchemaVersion));
    }
    if (auto error = archive.documents.validate()) return fail(*error);
    return archive;
}

// MARK: - Fusion

ConfigArchive::Documents ConfigArchive::applied(const Documents& current, ImportMode mode) const {
    Documents result = current;

    if (documents.hosts) {
        HostsDocument merged;
        merged.hosts = mode == ImportMode::replace
                           ? documents.hosts->hosts
                           : merge(current.hosts ? current.hosts->hosts : std::vector<TermixHost>{},
                                   documents.hosts->hosts);
        result.hosts = std::move(merged);
    }
    if (documents.snippets) {
        SnippetsDocument merged;
        merged.snippets = mode == ImportMode::replace
                               ? documents.snippets->snippets
                               : merge(current.snippets ? current.snippets->snippets : std::vector<Snippet>{},
                                       documents.snippets->snippets);
        result.snippets = std::move(merged);
    }
    if (documents.layouts) {
        LayoutsDocument merged;
        merged.layouts = mode == ImportMode::replace
                              ? documents.layouts->layouts
                              : merge(current.layouts ? current.layouts->layouts : std::vector<GridLayout>{},
                                      documents.layouts->layouts);
        result.layouts = std::move(merged);
    }
    if (documents.workspaces) {
        WorkspacesDocument merged;
        merged.workspaces =
            mode == ImportMode::replace
                ? documents.workspaces->workspaces
                : merge(current.workspaces ? current.workspaces->workspaces : std::vector<Workspace>{},
                        documents.workspaces->workspaces);
        result.workspaces = std::move(merged);
    }
    if (documents.preferences) {
        if (mode == ImportMode::replace) {
            result.preferences = documents.preferences;
        } else {
            PreferencesDocument merged;
            merged.dangerRules =
                merge(current.preferences ? current.preferences->dangerRules : std::vector<DangerRule>{},
                      documents.preferences->dangerRules);
            std::set<std::string> sections;
            if (current.preferences && current.preferences->collapsedSidebarSections) {
                for (const auto& section : *current.preferences->collapsedSidebarSections) sections.insert(section);
            }
            if (documents.preferences->collapsedSidebarSections) {
                for (const auto& section : *documents.preferences->collapsedSidebarSections) sections.insert(section);
            }
            merged.collapsedSidebarSections = std::vector<std::string>(sections.begin(), sections.end());
            merged.optionAsMeta = documents.preferences->optionAsMeta
                                      ? documents.preferences->optionAsMeta
                                      : (current.preferences ? current.preferences->optionAsMeta : std::nullopt);
            result.preferences = std::move(merged);
        }
    }
    if (documents.cronHistory) {
        CronHistoryDocument merged;
        merged.entries =
            mode == ImportMode::replace
                ? documents.cronHistory->entries
                : merge(current.cronHistory ? current.cronHistory->entries : std::vector<CronHistoryEntry>{},
                        documents.cronHistory->entries);
        result.cronHistory = std::move(merged);
    }

    return result;
}

// MARK: - Résumé

ConfigArchive::Summary ConfigArchive::summary(const Documents& current, ImportMode mode) const {
    Summary result;
    appendSummaryLine<TermixHost>(
        result.lines, "Hôtes", current.hosts ? &current.hosts->hosts : nullptr,
        documents.hosts ? &documents.hosts->hosts : nullptr, mode
    );
    appendSummaryLine<Snippet>(
        result.lines, "Snippets", current.snippets ? &current.snippets->snippets : nullptr,
        documents.snippets ? &documents.snippets->snippets : nullptr, mode
    );
    appendSummaryLine<GridLayout>(
        result.lines, "Dispositions", current.layouts ? &current.layouts->layouts : nullptr,
        documents.layouts ? &documents.layouts->layouts : nullptr, mode
    );
    appendSummaryLine<Workspace>(
        result.lines, "Workspaces", current.workspaces ? &current.workspaces->workspaces : nullptr,
        documents.workspaces ? &documents.workspaces->workspaces : nullptr, mode
    );
    appendSummaryLine<CronHistoryEntry>(
        result.lines, "Historique cron", current.cronHistory ? &current.cronHistory->entries : nullptr,
        documents.cronHistory ? &documents.cronHistory->entries : nullptr, mode
    );
    result.mergesPreferences = documents.preferences.has_value();
    return result;
}

std::set<Uuid> ConfigArchive::disappearingHostIDs(const Documents& current) const {
    if (!documents.hosts) return {};
    std::set<Uuid> kept;
    for (const auto& host : documents.hosts->hosts) kept.insert(host.id);

    std::set<Uuid> result;
    if (current.hosts) {
        for (const auto& host : current.hosts->hosts) {
            if (!kept.contains(host.id)) result.insert(host.id);
        }
    }
    return result;
}

// MARK: - JSON

void to_json(nlohmann::json& json, const ConfigArchive::Documents& documents) {
    json = nlohmann::json::object();
    setIfPresent(json, "hosts", documents.hosts);
    setIfPresent(json, "snippets", documents.snippets);
    setIfPresent(json, "layouts", documents.layouts);
    setIfPresent(json, "workspaces", documents.workspaces);
    setIfPresent(json, "preferences", documents.preferences);
    setIfPresent(json, "cronHistory", documents.cronHistory);
}

void from_json(const nlohmann::json& json, ConfigArchive::Documents& documents) {
    documents.hosts = getIfPresent<HostsDocument>(json, "hosts");
    documents.snippets = getIfPresent<SnippetsDocument>(json, "snippets");
    documents.layouts = getIfPresent<LayoutsDocument>(json, "layouts");
    documents.workspaces = getIfPresent<WorkspacesDocument>(json, "workspaces");
    documents.preferences = getIfPresent<PreferencesDocument>(json, "preferences");
    documents.cronHistory = getIfPresent<CronHistoryDocument>(json, "cronHistory");
}

void to_json(nlohmann::json& json, const ConfigArchive& archive) {
    json = nlohmann::json{
        {"schemaVersion", archive.schemaVersion},
        {"application", archive.application},
        {"exportedAt", archive.exportedAt},
        {"documents", archive.documents},
    };
}

void from_json(const nlohmann::json& json, ConfigArchive& archive) {
    archive.schemaVersion = json.at("schemaVersion").get<int>();
    archive.application = json.at("application").get<std::string>();
    archive.exportedAt = readDate(json, "exportedAt");
    archive.documents = json.at("documents").get<ConfigArchive::Documents>();
}

}  // namespace termix
