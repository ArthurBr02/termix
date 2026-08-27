#include "app/Workspace.hpp"

#include "support/JsonDate.hpp"
#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <stdexcept>

namespace termix {

void to_json(nlohmann::json& json, const PaneContent& content) {
    switch (content.kind()) {
        case PaneContent::Kind::LocalShell:
            json = nlohmann::json{{"localShell", nlohmann::json::object()}};
            return;
        case PaneContent::Kind::Ssh:
            json = nlohmann::json{{"ssh", nlohmann::json{{"hostID", *content.hostID()}}}};
            return;
    }
}

void from_json(const nlohmann::json& json, PaneContent& content) {
    if (json.contains("localShell")) {
        content = PaneContent::localShell();
    } else if (json.contains("ssh")) {
        content = PaneContent::ssh(json.at("ssh").at("hostID").get<Uuid>());
    } else {
        throw std::invalid_argument("contenu de pane inconnu");
    }
}

void to_json(nlohmann::json& json, const PaneSpec& spec) {
    json = nlohmann::json{
        {"content", spec.content},
        {"startupCommands", spec.startupCommands},
    };
    setIfPresent(json, "workingDirectory", spec.workingDirectory);
}

void from_json(const nlohmann::json& json, PaneSpec& spec) {
    spec.content = json.at("content").get<PaneContent>();
    spec.startupCommands = json.value("startupCommands", std::vector<std::string>{});
    spec.workingDirectory = getIfPresent<std::string>(json, "workingDirectory");
}

void to_json(nlohmann::json& json, const PaneAssignment& assignment) {
    json = nlohmann::json{
        {"cellID", assignment.cellID},
        {"spec", assignment.spec},
    };
}

void from_json(const nlohmann::json& json, PaneAssignment& assignment) {
    assignment.cellID = json.at("cellID").get<Uuid>();
    assignment.spec = json.at("spec").get<PaneSpec>();
}

std::optional<PaneSpec> Workspace::spec(const Uuid& cellID) const {
    const auto it = std::find_if(assignments.begin(), assignments.end(), [&](const PaneAssignment& assignment) {
        return assignment.cellID == cellID;
    });
    if (it == assignments.end()) return std::nullopt;
    return it->spec;
}

std::set<Uuid> Workspace::referencedHostIDs() const {
    std::set<Uuid> result;
    for (const auto& assignment : assignments) {
        if (assignment.spec.content.kind() == PaneContent::Kind::Ssh) {
            result.insert(*assignment.spec.content.hostID());
        }
    }
    return result;
}

void to_json(nlohmann::json& json, const Workspace& workspace) {
    json = nlohmann::json{
        {"id", workspace.id},
        {"name", workspace.name},
        {"layout", workspace.layout},
        {"assignments", workspace.assignments},
    };
    setIfPresent(json, "lastOpened", workspace.lastOpened);
}

void from_json(const nlohmann::json& json, Workspace& workspace) {
    workspace.id = json.at("id").get<Uuid>();
    workspace.name = json.at("name").get<std::string>();
    workspace.layout = json.at("layout").get<GridLayout>();
    workspace.assignments = json.at("assignments").get<std::vector<PaneAssignment>>();
    workspace.lastOpened = readOptionalDate(json, "lastOpened");
}

void to_json(nlohmann::json& json, const WorkspacesDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"workspaces", document.workspaces},
    };
}

void from_json(const nlohmann::json& json, WorkspacesDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.workspaces = json.at("workspaces").get<std::vector<Workspace>>();
}

}  // namespace termix
