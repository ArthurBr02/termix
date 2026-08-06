#pragma once

#include "app/Workspace.hpp"
#include "cron/CronHistoryStore.hpp"
#include "grid/GridLayout.hpp"
#include "snippets/Snippet.hpp"
#include "ssh/TermixHost.hpp"
#include "support/PreferencesStore.hpp"
#include "support/Result.hpp"
#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace termix {

/// Refus d'une archive, avant toute écriture.
struct ArchiveError {
    enum class Kind { NotAnArchive, SchemaTooRecent, DocumentTooRecent, Unreadable };

    Kind kind;
    std::string filename;
    int found = 0;
    int supported = 0;
    std::string reason;

    friend bool operator==(const ArchiveError&, const ArchiveError&) = default;

    [[nodiscard]] static ArchiveError notAnArchive();
    [[nodiscard]] static ArchiveError schemaTooRecent(int found, int supported);
    [[nodiscard]] static ArchiveError documentTooRecent(std::string filename, int found, int supported);
    [[nodiscard]] static ArchiveError unreadable(std::string reason);

    [[nodiscard]] std::string message() const;
};

/// Toute la configuration de Termix en un seul fichier : sauvegarde, transport d'une machine à
/// l'autre, passage de macOS à Linux.
///
/// Chaque document embarqué garde **son propre** `schemaVersion`. C'est ce qui rend l'archive
/// relisible par l'autre implémentation : elle n'a pas à connaître la version de l'archive pour
/// savoir ce qu'elle sait faire d'un `hosts.json`.
struct ConfigArchive {
    static constexpr int currentSchemaVersion = 1;
    static constexpr const char* applicationName = "Termix";

    int schemaVersion = currentSchemaVersion;
    std::string application = applicationName;
    std::string exportedAt;  // ISO-8601, cf. la règle du CLAUDE.md racine.

    /// Toutes les sections sont facultatives : l'export en écrit six, mais une archive partielle
    /// reste lisible sans changer de schéma.
    struct Documents {
        std::optional<HostsDocument> hosts;
        std::optional<SnippetsDocument> snippets;
        std::optional<LayoutsDocument> layouts;
        std::optional<WorkspacesDocument> workspaces;
        std::optional<PreferencesDocument> preferences;
        std::optional<CronHistoryDocument> cronHistory;

        /// `nullopt` si tout est dans les bornes ; sinon la première section trop récente
        /// rencontrée, dans l'ordre où elles sont vérifiées.
        [[nodiscard]] std::optional<ArchiveError> validate() const;
    };

    Documents documents;

    enum class ImportMode { merge, replace };

    [[nodiscard]] static std::string label(ImportMode mode) {
        return mode == ImportMode::merge ? "Fusionner" : "Remplacer";
    }

    [[nodiscard]] std::string encoded() const;

    // MARK: - Fusion

    /// Même identifiant : l'entrant gagne. Identifiant inconnu : ajout. Rien n'est jamais retiré.
    template <typename T>
    [[nodiscard]] static std::vector<T> merge(const std::vector<T>& current, const std::vector<T>& incoming) {
        std::vector<T> result = current;
        std::unordered_map<Uuid, size_t> index;
        for (size_t i = 0; i < result.size(); ++i) index.emplace(result[i].id, i);
        for (const auto& element : incoming) {
            if (const auto it = index.find(element.id); it != index.end()) {
                result[it->second] = element;
            } else {
                index.emplace(element.id, result.size());
                result.push_back(element);
            }
        }
        return result;
    }

    [[nodiscard]] Documents applied(const Documents& current, ImportMode mode) const;

    // MARK: - Résumé

    /// Ce que l'import ferait, sans le faire. Alimente la feuille de confirmation.
    struct Summary {
        struct Line {
            std::string label;
            int added = 0;
            int updated = 0;
            int removed = 0;

            [[nodiscard]] bool isEmpty() const { return added == 0 && updated == 0 && removed == 0; }
        };

        std::vector<Line> lines;
        bool mergesPreferences = false;

        [[nodiscard]] int removedTotal() const {
            int total = 0;
            for (const auto& line : lines) total += line.removed;
            return total;
        }
    };

    [[nodiscard]] Summary summary(const Documents& current, ImportMode mode) const;

    /// Hôtes que le mode « Remplacer » ferait disparaître : les panes qui s'y connectent
    /// deviendront orphelins, et l'utilisateur doit le savoir avant de valider.
    [[nodiscard]] std::set<Uuid> disappearingHostIDs(const Documents& current) const;
};

void to_json(nlohmann::json& json, const ConfigArchive::Documents& documents);
void from_json(const nlohmann::json& json, ConfigArchive::Documents& documents);
void to_json(nlohmann::json& json, const ConfigArchive& archive);
void from_json(const nlohmann::json& json, ConfigArchive& archive);

/// Décode et refuse **avant** d'appliquer quoi que ce soit : ni l'archive ni aucune de ses sections
/// ne doit venir d'une version qui en sait plus que celle-ci. Fonction libre plutôt que méthode
/// statique de `ConfigArchive` : `Result<ConfigArchive, E>` stocke un `ConfigArchive` par valeur, ce
/// qui exige le type complet — impossible depuis l'intérieur de sa propre définition.
[[nodiscard]] Result<ConfigArchive, ArchiveError> decodeConfigArchive(const std::string& text);

}  // namespace termix
