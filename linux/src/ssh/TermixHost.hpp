#pragma once

#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Un hôte SSH tel que Termix le gère.
///
/// **Sans aucun rapport avec `~/.ssh/config`** : Termix ne lit ni n'écrit ce fichier. Un hôte est
/// une fiche autonome qui porte tout ce qu'il faut pour se connecter, et Termix passe ces
/// informations en clair sur la ligne de commande de `ssh`. Conséquence assumée : l'alias n'existe
/// que dans Termix, `ssh mon-hôte` depuis un autre terminal ne le connaît pas.
struct TermixHost {
    Uuid id = Uuid::random();
    /// Nom affiché, libre. Sert d'étiquette, pas de résolution : il peut contenir des espaces.
    std::string name;
    /// Adresse à joindre : nom DNS ou IP.
    std::string hostName;
    std::optional<std::string> user;
    /// `nullopt` vaut 22, le port que `ssh` prendrait de lui-même.
    std::optional<int> port;
    std::optional<std::string> identityFile;
    /// Rebond par un autre hôte de Termix. Un hôte de rebond extérieur se déclare comme un hôte
    /// Termix ordinaire, ou via `extraOptions`.
    std::optional<Uuid> proxyJumpID;
    /// Options `-o` brutes, pour ce que la fiche n'expose pas.
    std::vector<std::string> extraOptions;
    /// `ForwardAgent`. Absent des fiches antérieures à l'option : coché, comme sur une fiche neuve.
    bool forwardAgent = true;

    // Métadonnées propres à Termix.
    bool isProduction = false;
    std::optional<std::string> symbolName;
    std::optional<std::string> lastConnected;  // ISO-8601, cf. la règle du CLAUDE.md racine.
    std::optional<std::string> note;
    /// Groupe d'appartenance, libre. Aucune catégorie n'existe en dehors des hôtes qui la portent.
    std::optional<std::string> category;

    friend bool operator==(const TermixHost&, const TermixHost&) = default;

    [[nodiscard]] std::string subtitle() const;
};

void to_json(nlohmann::json& json, const TermixHost& host);
void from_json(const nlohmann::json& json, TermixHost& host);

/// Document `hosts.json`.
struct HostsDocument {
    static constexpr const char* filename = "hosts.json";
    /// 3 : `category` facultative. 2 : `lastConnected` en ISO-8601 plutôt qu'en nombre.
    static constexpr int currentSchemaVersion = 3;

    int schemaVersion = currentSchemaVersion;
    std::vector<TermixHost> hosts;
};

void to_json(nlohmann::json& json, const HostsDocument& document);
void from_json(const nlohmann::json& json, HostsDocument& document);

/// Tout ce qu'il faut pour lancer une session vers un hôte, figé au moment de l'ouverture.
///
/// La session ne garde pas de référence vers le magasin : modifier une fiche ne doit pas changer
/// sous les pieds d'une connexion déjà en cours. Jamais sérialisé.
struct SSHTarget {
    Uuid hostID;
    std::string displayName;
    /// Arguments passés à `/usr/bin/ssh`, dans l'ordre.
    std::vector<std::string> arguments;

    friend bool operator==(const SSHTarget&, const SSHTarget&) = default;
};

}  // namespace termix
