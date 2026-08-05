#pragma once

#include "support/Paths.hpp"
#include "support/Result.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>

namespace termix {

/// Une erreur de lecture ou d'écriture, présentable telle quelle à l'utilisateur.
struct StoreError {
    enum class Kind { SchemaTooRecent, Unreadable };

    Kind kind;
    std::string filename;
    int found = 0;
    int supported = 0;
    std::string reason;

    friend bool operator==(const StoreError&, const StoreError&) = default;

    [[nodiscard]] static StoreError schemaTooRecent(std::string filename, int found, int supported);
    [[nodiscard]] static StoreError unreadable(std::string filename, std::string reason);

    [[nodiscard]] std::string message() const;
};

/// Lecture et écriture des documents JSON de l'application.
///
/// Chaque document porte un `schemaVersion` : `T::filename`, `T::currentSchemaVersion` (statiques)
/// et `document.schemaVersion` (membre). Un fichier écrit par une version plus récente de Termix
/// est refusé et laissé intact plutôt que réécrit par-dessus.
class JsonStore {
public:
    /// - Parameter directory: dossier de travail ; `Paths::configDirectory()` par défaut.
    explicit JsonStore(std::optional<std::filesystem::path> directory = std::nullopt)
        : directory_(directory ? std::move(*directory) : Paths::configDirectory()) {}

    /// Rend `std::nullopt` quand le fichier n'existe pas encore — cas normal d'une première
    /// ouverture, pas une erreur.
    template <typename T>
    [[nodiscard]] Result<std::optional<T>, StoreError> load() const {
        const auto path = directory_ / T::filename;
        std::error_code exists;
        if (!std::filesystem::exists(path, exists)) return std::optional<T>{std::nullopt};

        std::string text;
        if (auto read = readFile(path); read.ok()) {
            text = std::move(read.value());
        } else {
            return fail(StoreError::unreadable(T::filename, read.error()));
        }

        nlohmann::json parsed;
        try {
            parsed = nlohmann::json::parse(text);
        } catch (const std::exception& error) {
            return fail(StoreError::unreadable(T::filename, error.what()));
        }

        // On lit d'abord le seul numéro de schéma : décoder le document entier avec un schéma
        // inconnu produirait des erreurs incompréhensibles, voire des données tronquées.
        if (!parsed.contains("schemaVersion") || !parsed.at("schemaVersion").is_number_integer()) {
            return fail(StoreError::unreadable(T::filename, "numéro de schéma absent"));
        }
        const int found = parsed.at("schemaVersion").get<int>();
        if (found > T::currentSchemaVersion) {
            return fail(StoreError::schemaTooRecent(T::filename, found, T::currentSchemaVersion));
        }

        try {
            return std::optional<T>{parsed.get<T>()};
        } catch (const std::exception& error) {
            return fail(StoreError::unreadable(T::filename, error.what()));
        }
    }

    template <typename T>
    [[nodiscard]] Result<void, StoreError> save(const T& document) const {
        std::error_code errorCode;
        std::filesystem::create_directories(directory_, errorCode);
        if (errorCode) return fail(StoreError::unreadable(T::filename, errorCode.message()));

        // Lisible et diffable : ces fichiers sont faits pour être inspectés à la main.
        const nlohmann::json json = document;
        const auto text = json.dump(2);

        const auto path = directory_ / T::filename;
        if (auto written = writeFileAtomically(path, text); !written.ok()) {
            return fail(StoreError::unreadable(T::filename, written.error()));
        }
        return Result<void, StoreError>::success();
    }

private:
    [[nodiscard]] Result<std::string, std::string> readFile(const std::filesystem::path& path) const;
    /// Écriture atomique : une coupure en cours d'écriture ne doit pas laisser un fichier tronqué
    /// à la place des dispositions de l'utilisateur — on écrit dans un temporaire du même dossier
    /// puis on renomme, seule façon d'obtenir un remplacement atomique sur un système de fichiers
    /// POSIX.
    [[nodiscard]] Result<void, std::string> writeFileAtomically(
        const std::filesystem::path& path, const std::string& content
    ) const;

    std::filesystem::path directory_;
};

}  // namespace termix
