import Foundation

/// Ce qu'une cellule doit rouvrir quand on restaure un workspace.
enum PaneContent: Codable, Equatable, Hashable, Sendable {
    case localShell
    /// Hôte de Termix, référencé par identifiant : renommer un hôte ne doit pas casser les
    /// workspaces qui s'en servent.
    case ssh(hostID: UUID)
}

/// Contenu enregistré d'une cellule.
struct PaneSpec: Codable, Equatable, Sendable {
    var content: PaneContent
    /// Répertoire à retrouver à la réouverture. Local seulement : côté distant, le chemin dépend du
    /// serveur et se rejoue par un `cd` une fois connecté.
    var workingDirectory: String?
    /// Commandes envoyées à l'ouverture de la session.
    var startupCommands: [String]

    init(
        content: PaneContent,
        workingDirectory: String? = nil,
        startupCommands: [String] = []
    ) {
        self.content = content
        self.workingDirectory = workingDirectory
        self.startupCommands = startupCommands
    }
}

/// Affectation d'un contenu à une cellule.
///
/// Un tableau plutôt qu'un dictionnaire `[UUID: PaneSpec]` : `Codable` sérialise les dictionnaires
/// à clé non-textuelle en une liste alternant clés et valeurs, illisible dans un fichier qu'on veut
/// pouvoir ouvrir à la main.
struct PaneAssignment: Codable, Equatable, Sendable {
    var cellID: UUID
    var spec: PaneSpec
}

/// Une grille **et** ce qui tourne dedans.
///
/// La disposition est copiée dans le workspace au lieu d'être référencée par identifiant comme le
/// prévoyait le plan. Un workspace dont la disposition aurait été supprimée serait irréparable :
/// les affectations pointent sur des identifiants de cellules qui n'existeraient plus nulle part.
/// Le niveau « disposition réutilisable » reste utile à la création, pas après.
struct Workspace: Codable, Equatable, Sendable, Identifiable {
    var id: UUID
    var name: String
    var layout: GridLayout
    var assignments: [PaneAssignment]
    var lastOpened: Date?

    init(
        id: UUID = UUID(),
        name: String,
        layout: GridLayout,
        assignments: [PaneAssignment],
        lastOpened: Date? = nil
    ) {
        self.id = id
        self.name = name
        self.layout = layout
        self.assignments = assignments
        self.lastOpened = lastOpened
    }

    func spec(for cellID: UUID) -> PaneSpec? {
        assignments.first { $0.cellID == cellID }?.spec
    }

    /// Hôtes utilisés, pour repérer d'un coup d'œil ceux qui auraient disparu.
    var referencedHostIDs: Set<UUID> {
        Set(assignments.compactMap { assignment in
            if case let .ssh(hostID) = assignment.spec.content { return hostID }
            return nil
        })
    }

    var paneCount: Int { layout.cells.count }
}

struct WorkspacesDocument: StoredDocument {
    static let filename = "workspaces.json"
    /// 2 : `lastOpened` passe du nombre à l'ISO-8601.
    static let currentSchemaVersion = 2

    var schemaVersion: Int = Self.currentSchemaVersion
    var workspaces: [Workspace] = []
}
