import Foundation

/// Toute la configuration de Termix en un seul fichier : sauvegarde, transport d'une machine à
/// l'autre, passage de macOS à Linux.
///
/// Chaque document embarqué garde **son propre** `schemaVersion`. C'est ce qui rend l'archive
/// relisible par l'autre implémentation : elle n'a pas à connaître la version de l'archive pour
/// savoir ce qu'elle sait faire d'un `hosts.json`.
struct ConfigArchive: Codable, Sendable {
    static let currentSchemaVersion = 1
    static let application = "Termix"

    var schemaVersion: Int = Self.currentSchemaVersion
    var application: String = Self.application
    var exportedAt: Date
    var documents: Documents

    /// Toutes les sections sont facultatives : l'export en écrit six, mais une archive partielle
    /// reste lisible sans changer de schéma.
    struct Documents: Codable, Sendable {
        var hosts: HostsDocument?
        var snippets: SnippetsDocument?
        var layouts: LayoutsDocument?
        var workspaces: WorkspacesDocument?
        var preferences: PreferencesDocument?
        var cronHistory: CronHistoryDocument?
    }

    enum ImportMode: String, CaseIterable, Sendable {
        case merge
        case replace

        var label: String {
            switch self {
            case .merge: "Fusionner"
            case .replace: "Remplacer"
            }
        }
    }

    enum ArchiveError: Error, Equatable, CustomStringConvertible {
        case notAnArchive
        case schemaTooRecent(found: Int, supported: Int)
        case documentTooRecent(filename: String, found: Int, supported: Int)
        case unreadable(reason: String)

        var description: String {
            switch self {
            case .notAnArchive:
                "Ce fichier n'est pas un export de configuration Termix."
            case let .schemaTooRecent(found, supported):
                """
                Cet export a été écrit par une version plus récente de Termix \
                (schéma \(found), cette version en gère \(supported)). Rien n'a été importé.
                """
            case let .documentTooRecent(filename, found, supported):
                """
                La section « \(filename) » de cet export vient d'une version plus récente de Termix \
                (schéma \(found), cette version en gère \(supported)). Rien n'a été importé.
                """
            case let .unreadable(reason):
                "Export illisible : \(reason)"
            }
        }
    }

    // MARK: - Codage

    func encoded() throws -> Data {
        try JSONStore.makeEncoder().encode(self)
    }

    /// Refuse **avant** d'appliquer quoi que ce soit : ni l'archive ni aucune de ses sections ne
    /// doit venir d'une version qui en sait plus que celle-ci.
    static func decoded(from data: Data) throws -> ConfigArchive {
        let archive: ConfigArchive
        do {
            archive = try JSONStore.makeDecoder().decode(ConfigArchive.self, from: data)
        } catch {
            guard (try? JSONSerialization.jsonObject(with: data)) != nil else {
                throw ArchiveError.unreadable(reason: error.localizedDescription)
            }
            throw ArchiveError.notAnArchive
        }

        guard archive.schemaVersion <= currentSchemaVersion else {
            throw ArchiveError.schemaTooRecent(
                found: archive.schemaVersion, supported: currentSchemaVersion
            )
        }
        try archive.documents.validate()
        return archive
    }

    // MARK: - Fusion

    /// Même identifiant : l'entrant gagne. Identifiant inconnu : ajout. Rien n'est jamais retiré.
    static func merge<T: Identifiable>(_ current: [T], with incoming: [T]) -> [T] {
        var result = current
        var index = Dictionary(
            current.enumerated().map { ($0.element.id, $0.offset) }, uniquingKeysWith: { first, _ in first }
        )
        for element in incoming {
            if let position = index[element.id] {
                result[position] = element
            } else {
                index[element.id] = result.count
                result.append(element)
            }
        }
        return result
    }

    func applied(to current: Documents, mode: ImportMode) -> Documents {
        var result = current
        if let hosts = documents.hosts {
            result.hosts = HostsDocument(hosts: mode == .replace
                ? hosts.hosts
                : Self.merge(current.hosts?.hosts ?? [], with: hosts.hosts))
        }
        if let snippets = documents.snippets {
            result.snippets = SnippetsDocument(snippets: mode == .replace
                ? snippets.snippets
                : Self.merge(current.snippets?.snippets ?? [], with: snippets.snippets))
        }
        if let layouts = documents.layouts {
            result.layouts = LayoutsDocument(layouts: mode == .replace
                ? layouts.layouts
                : Self.merge(current.layouts?.layouts ?? [], with: layouts.layouts))
        }
        if let workspaces = documents.workspaces {
            result.workspaces = WorkspacesDocument(workspaces: mode == .replace
                ? workspaces.workspaces
                : Self.merge(current.workspaces?.workspaces ?? [], with: workspaces.workspaces))
        }
        if let preferences = documents.preferences {
            result.preferences = mode == .replace
                ? preferences
                : PreferencesDocument(
                    dangerRules: Self.merge(
                        current.preferences?.dangerRules ?? [], with: preferences.dangerRules
                    ),
                    collapsedSidebarSections: Set(
                        (current.preferences?.collapsedSidebarSections ?? [])
                            + (preferences.collapsedSidebarSections ?? [])
                    ).sorted(),
                    optionAsMeta: preferences.optionAsMeta ?? current.preferences?.optionAsMeta
                )
        }
        if let cronHistory = documents.cronHistory {
            result.cronHistory = CronHistoryDocument(entries: mode == .replace
                ? cronHistory.entries
                : Self.merge(current.cronHistory?.entries ?? [], with: cronHistory.entries))
        }
        return result
    }

    // MARK: - Résumé

    /// Ce que l'import ferait, sans le faire. Alimente la feuille de confirmation.
    struct Summary: Equatable, Sendable {
        struct Line: Equatable, Sendable, Identifiable {
            var label: String
            var added: Int
            var updated: Int
            var removed: Int

            var id: String { label }
            var isEmpty: Bool { added == 0 && updated == 0 && removed == 0 }
        }

        var lines: [Line] = []
        var mergesPreferences = false

        var removedTotal: Int { lines.reduce(0) { $0 + $1.removed } }
    }

    func summary(against current: Documents, mode: ImportMode) -> Summary {
        var summary = Summary()
        func line<T: Identifiable>(_ label: String, _ before: [T]?, _ after: [T]?) {
            guard let after else { return }
            let existing = Set((before ?? []).map(\.id))
            let incoming = Set(after.map(\.id))
            summary.lines.append(Summary.Line(
                label: label,
                added: incoming.subtracting(existing).count,
                updated: incoming.intersection(existing).count,
                removed: mode == .replace ? existing.subtracting(incoming).count : 0
            ))
        }
        line("Hôtes", current.hosts?.hosts, documents.hosts?.hosts)
        line("Snippets", current.snippets?.snippets, documents.snippets?.snippets)
        line("Dispositions", current.layouts?.layouts, documents.layouts?.layouts)
        line("Workspaces", current.workspaces?.workspaces, documents.workspaces?.workspaces)
        line("Historique cron", current.cronHistory?.entries, documents.cronHistory?.entries)
        summary.mergesPreferences = documents.preferences.map { _ in true } ?? false
        return summary
    }

    /// Hôtes que le mode « Remplacer » ferait disparaître : les panes qui s'y connectent
    /// deviendront orphelins, et l'utilisateur doit le savoir avant de valider.
    func disappearingHostIDs(against current: Documents) -> Set<UUID> {
        guard let incoming = documents.hosts?.hosts else { return [] }
        let kept = Set(incoming.map(\.id))
        return Set((current.hosts?.hosts ?? []).map(\.id)).subtracting(kept)
    }
}

private extension ConfigArchive.Documents {
    func validate() throws {
        try check(hosts)
        try check(snippets)
        try check(layouts)
        try check(workspaces)
        try check(preferences)
        try check(cronHistory)
    }

    func check<T: StoredDocument>(_ document: T?) throws {
        guard let document, document.schemaVersion > T.currentSchemaVersion else { return }
        throw ConfigArchive.ArchiveError.documentTooRecent(
            filename: T.filename,
            found: document.schemaVersion,
            supported: T.currentSchemaVersion
        )
    }
}
