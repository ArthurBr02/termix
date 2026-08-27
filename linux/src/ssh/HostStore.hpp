#pragma once

#include "ssh/ControlChannel.hpp"
#include "ssh/SSHCommandBuilder.hpp"
#include "ssh/TermixHost.hpp"
#include "support/JsonStore.hpp"
#include "support/Uuid.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Les hôtes SSH de Termix.
///
/// Magasin autonome, sans aucun lien avec `~/.ssh/config` : Termix ne lit ni n'écrit ce fichier.
/// Tout vit dans `hosts.json`, au même endroit et au même format que les dispositions.
///
/// Sans Qt, contrairement à `LayoutStore` et `WorkspaceStore` : ce magasin a une suite jumelle
/// (`HostStoreTests.swift`), donc il doit rester atteignable depuis `termix_tests`, qui ne lie que
/// `termix_core`. La notification de changement passe par un `std::function` plutôt que par un
/// signal.
class HostStore {
public:
    explicit HostStore(JsonStore store = JsonStore());

    /// Appelé après chaque mutation, comme le ferait `@Observable` côté macOS.
    void setOnChange(std::function<void()> onChange);

    /// Idempotent : plusieurs fenêtres appellent `load` au démarrage, une seule doit lire le disque.
    void load();

    [[nodiscard]] const std::vector<TermixHost>& hosts() const { return hosts_; }
    [[nodiscard]] const TermixHost* find(const Uuid& id) const;
    /// Dernière erreur de lecture ou d'écriture, à présenter à l'utilisateur.
    [[nodiscard]] const std::optional<std::string>& lastError() const { return lastError_; }
    /// Pourquoi le multiplexage est indisponible, s'il l'est. Les sessions s'ouvrent quand même,
    /// mais le canal de contrôle ne pourra rien faire — autant que ça se voie.
    [[nodiscard]] const std::optional<std::string>& multiplexingError() const { return multiplexingError_; }

    /// Crée ou remplace un hôte, puis enregistre.
    ///
    /// Rend vrai quand la modification exige de tuer le maître de multiplexage (`-O exit`) pour
    /// prendre effet. Côté macOS `save` s'en charge lui-même ; ici c'est la couche applicative,
    /// `HostStore` n'ouvrant aucun processus.
    [[nodiscard]] bool save(TermixHost host);

    void remove(const Uuid& id);
    void markConnected(const Uuid& id);
    void setProduction(bool isProduction, const Uuid& id);

    /// Rien ne déclare une catégorie : elle naît et meurt avec les hôtes qui la portent.
    [[nodiscard]] std::vector<std::string> categories() const;
    [[nodiscard]] std::vector<TermixHost> hostsIn(const std::optional<std::string>& category) const;
    void setCategory(std::optional<std::string> category, const Uuid& id);
    void renameCategory(const std::string& category, const std::string& newName);
    /// Défait le groupe sans toucher à ses hôtes : ils retombent parmi les sans-catégorie.
    void clearCategory(const std::string& category);

    /// Hôtes pouvant servir de rebond à `host` : tous les autres, moins ceux qui créeraient un
    /// cycle en passant par lui.
    [[nodiscard]] std::vector<TermixHost> possibleJumpHosts(const TermixHost& host) const;

    /// Prépare une session vers un hôte, ou explique pourquoi elle est impossible.
    [[nodiscard]] Result<SSHTarget, SSHCommandBuilder::BuildError> target(
        const Uuid& id, std::optional<std::string> initialDirectory = std::nullopt
    );

    /// De quoi parler au canal de contrôle d'un hôte. Le canal ne se connecte pas de lui-même :
    /// sans session ouverte vers cet hôte, ses commandes répondront « indisponible ».
    [[nodiscard]] std::optional<ControlEndpoint> controlEndpoint(const Uuid& id);

    [[nodiscard]] HostsDocument snapshot() const;
    void adopt(HostsDocument document);

    /// Une catégorie faite d'espaces ne doit jamais exister : normalisée à l'entrée du magasin.
    [[nodiscard]] static std::optional<std::string> normalized(const std::optional<std::string>& category);

private:
    void sort();
    void persist();
    void notify() const;
    /// Recalculé à chaque ouverture de session plutôt que mémorisé au lancement : deux `lstat`, et
    /// le dossier a pu être déplacé ou rouvert depuis. Un échec ne bloque pas la connexion — on
    /// perd le multiplexage, pas le terminal.
    [[nodiscard]] std::optional<std::string> controlPath();
    [[nodiscard]] SSHCommandBuilder::Resolve resolver() const;

    JsonStore store_;
    std::vector<TermixHost> hosts_;
    std::optional<std::string> lastError_;
    std::optional<std::string> multiplexingError_;
    std::function<void()> onChange_;
    bool hasLoaded_ = false;
};

}  // namespace termix
