import Foundation

/// Le groupe de panes qui reçoivent ce qu'on tape ailleurs.
///
/// Un seul groupe par fenêtre : deux groupes simultanés seraient impossibles à lire à l'écran, et
/// la question « où part ce que je tape ? » doit avoir une réponse d'un coup d'œil.
@MainActor
@Observable
final class InputBroadcaster {
    /// Cellules en écoute. Un groupe d'une seule cellule n'a pas de sens : on diffuserait à
    /// personne tout en affichant un indicateur alarmant.
    private(set) var members: Set<UUID> = []

    var isActive: Bool { members.count > 1 }

    func contains(_ cellID: UUID) -> Bool { isActive && members.contains(cellID) }

    func toggle(_ cellID: UUID) {
        if members.contains(cellID) {
            members.remove(cellID)
            if members.count < 2 { members.removeAll() }
        } else {
            members.insert(cellID)
        }
    }

    func set(_ cells: some Sequence<UUID>) {
        members = Set(cells)
        if members.count < 2 { members.removeAll() }
    }

    func stop() {
        members.removeAll()
    }

    /// Retire une cellule fermée, sans quoi le groupe garderait une cible qui n'existe plus.
    func forget(_ cellID: UUID) {
        guard members.contains(cellID) else { return }
        toggle(cellID)
    }

    /// Cellules qui doivent recevoir une copie de ce qui est tapé dans `origin`.
    func targets(from origin: UUID) -> [UUID] {
        guard contains(origin) else { return [] }
        return members.subtracting([origin]).sorted { $0.uuidString < $1.uuidString }
    }
}
