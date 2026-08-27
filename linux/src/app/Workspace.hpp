#pragma once

#include "grid/GridLayout.hpp"
#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace termix {

/// Ce qu'une cellule doit rouvrir quand on restaure un workspace.
///
/// Sérialisé comme l'énumération `Codable` à cas associés de Swift : un objet à une seule clé,
/// `{"localShell": {}}` ou `{"ssh": {"hostID": "..."}}`.
class PaneContent {
public:
    enum class Kind { LocalShell, Ssh };

    PaneContent() = default;

    [[nodiscard]] static PaneContent localShell() { return PaneContent(Kind::LocalShell, std::nullopt); }
    /// Hôte de Termix, référencé par identifiant : renommer un hôte ne doit pas casser les
    /// workspaces qui s'en servent.
    [[nodiscard]] static PaneContent ssh(Uuid hostID) { return PaneContent(Kind::Ssh, hostID); }

    [[nodiscard]] Kind kind() const { return kind_; }
    [[nodiscard]] const std::optional<Uuid>& hostID() const { return hostID_; }

    friend bool operator==(const PaneContent&, const PaneContent&) = default;

private:
    PaneContent(Kind kind, std::optional<Uuid> hostID) : kind_(kind), hostID_(hostID) {}

    Kind kind_ = Kind::LocalShell;
    std::optional<Uuid> hostID_;
};

void to_json(nlohmann::json& json, const PaneContent& content);
void from_json(const nlohmann::json& json, PaneContent& content);

/// Contenu enregistré d'une cellule.
struct PaneSpec {
    PaneContent content;
    /// Répertoire à retrouver à la réouverture. Local seulement : côté distant, le chemin dépend du
    /// serveur et se rejoue par un `cd` une fois connecté.
    std::optional<std::string> workingDirectory;
    /// Commandes envoyées à l'ouverture de la session.
    std::vector<std::string> startupCommands;

    friend bool operator==(const PaneSpec&, const PaneSpec&) = default;
};

void to_json(nlohmann::json& json, const PaneSpec& spec);
void from_json(const nlohmann::json& json, PaneSpec& spec);

/// Affectation d'un contenu à une cellule.
struct PaneAssignment {
    Uuid cellID;
    PaneSpec spec;

    friend bool operator==(const PaneAssignment&, const PaneAssignment&) = default;
};

void to_json(nlohmann::json& json, const PaneAssignment& assignment);
void from_json(const nlohmann::json& json, PaneAssignment& assignment);

/// Une grille **et** ce qui tourne dedans.
struct Workspace {
    Uuid id = Uuid::random();
    std::string name;
    GridLayout layout;
    std::vector<PaneAssignment> assignments;
    std::optional<std::string> lastOpened;  // ISO-8601, cf. la règle du CLAUDE.md racine.

    friend bool operator==(const Workspace&, const Workspace&) = default;

    [[nodiscard]] std::optional<PaneSpec> spec(const Uuid& cellID) const;

    /// Hôtes utilisés, pour repérer d'un coup d'œil ceux qui auraient disparu.
    [[nodiscard]] std::set<Uuid> referencedHostIDs() const;

    [[nodiscard]] int paneCount() const { return static_cast<int>(layout.cells.size()); }
};

void to_json(nlohmann::json& json, const Workspace& workspace);
void from_json(const nlohmann::json& json, Workspace& workspace);

/// Document `workspaces.json`.
struct WorkspacesDocument {
    static constexpr const char* filename = "workspaces.json";
    /// 2 : `lastOpened` en ISO-8601 plutôt qu'en nombre.
    static constexpr int currentSchemaVersion = 2;

    int schemaVersion = currentSchemaVersion;
    std::vector<Workspace> workspaces;
};

void to_json(nlohmann::json& json, const WorkspacesDocument& document);
void from_json(const nlohmann::json& json, WorkspacesDocument& document);

}  // namespace termix
