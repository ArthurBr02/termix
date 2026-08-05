import Foundation

/// Un hôte SSH tel que Termix le gère.
///
/// **Sans aucun rapport avec `~/.ssh/config`** : Termix ne lit ni n'écrit ce fichier. Un hôte est
/// une fiche autonome qui porte tout ce qu'il faut pour se connecter, et Termix passe ces
/// informations en clair sur la ligne de commande de `ssh`. Conséquence assumée : l'alias n'existe
/// que dans Termix, `ssh mon-hôte` depuis un autre terminal ne le connaît pas.
struct TermixHost: Codable, Equatable, Sendable, Identifiable {
    var id: UUID
    /// Nom affiché, libre. Sert d'étiquette, pas de résolution : il peut contenir des espaces.
    var name: String
    /// Adresse à joindre : nom DNS ou IP.
    var hostName: String
    var user: String?
    /// `nil` vaut 22, le port que `ssh` prendrait de lui-même.
    var port: Int?
    var identityFile: String?
    /// Rebond par un autre hôte de Termix. Un hôte de rebond extérieur se déclare comme un hôte
    /// Termix ordinaire, ou via `extraOptions`.
    var proxyJumpID: UUID?
    /// Options `-o` brutes, pour ce que la fiche n'expose pas.
    var extraOptions: [String]

    // Métadonnées propres à Termix.
    var isProduction: Bool
    var symbolName: String?
    var lastConnected: Date?
    var note: String?
    /// Groupe d'appartenance, libre. Aucune catégorie n'existe en dehors des hôtes qui la portent.
    var category: String?

    init(
        id: UUID = UUID(),
        name: String,
        hostName: String,
        user: String? = nil,
        port: Int? = nil,
        identityFile: String? = nil,
        proxyJumpID: UUID? = nil,
        extraOptions: [String] = [],
        isProduction: Bool = false,
        symbolName: String? = nil,
        lastConnected: Date? = nil,
        note: String? = nil,
        category: String? = nil
    ) {
        self.id = id
        self.name = name
        self.hostName = hostName
        self.user = user
        self.port = port
        self.identityFile = identityFile
        self.proxyJumpID = proxyJumpID
        self.extraOptions = extraOptions
        self.isProduction = isProduction
        self.symbolName = symbolName
        self.lastConnected = lastConnected
        self.note = note
        self.category = category
    }

    /// Ce qu'affiche la barre latérale sous le nom.
    var subtitle: String {
        var parts: [String] = []
        if let user, !user.isEmpty { parts.append(user) }
        parts.append(hostName)
        if let port, port != 22 { parts.append("port \(port)") }
        return parts.joined(separator: " · ")
    }
}

struct HostsDocument: StoredDocument {
    static let filename = "hosts.json"
    /// 3 : `category` facultative. 2 : `lastConnected` passe du nombre à l'ISO-8601.
    static let currentSchemaVersion = 3

    var schemaVersion: Int = Self.currentSchemaVersion
    var hosts: [TermixHost] = []
}

/// Tout ce qu'il faut pour lancer une session vers un hôte, figé au moment de l'ouverture.
///
/// La session ne garde pas de référence vers le magasin : modifier une fiche ne doit pas changer
/// sous les pieds d'une connexion déjà en cours.
struct SSHTarget: Equatable, Hashable, Sendable {
    var hostID: UUID
    var displayName: String
    /// Arguments passés à `/usr/bin/ssh`, dans l'ordre.
    var arguments: [String]
}
