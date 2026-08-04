import Foundation

/// Associe une session à chaque cellule de la grille.
///
/// Une cellule sans session n'est pas une anomalie : c'est une cellule vidée par une fermeture que
/// la géométrie n'a pas permis d'absorber, et le pane y affiche un lanceur.
@MainActor
@Observable
final class SessionManager {
    private(set) var sessions: [UUID: LocalSession] = [:]

    subscript(cellID: UUID) -> LocalSession? { sessions[cellID] }

    @discardableResult
    func startLocalShell(in cellID: UUID, directory: String? = nil) -> LocalSession {
        if let existing = sessions[cellID] { return existing }
        let session = LocalSession()
        sessions[cellID] = session
        session.start(in: directory)
        return session
    }

    /// Coupe la session d'une cellule et oublie la cellule.
    func discard(_ cellID: UUID) {
        guard let session = sessions.removeValue(forKey: cellID) else { return }
        session.terminate()
    }

    /// Réaffecte les sessions d'un jeu de cellules à un autre, dans l'ordre.
    ///
    /// Les sessions en trop sont coupées : la nouvelle disposition a moins de cellules que
    /// l'ancienne, et une session sans cellule serait un shell invisible impossible à fermer.
    func remap(from previous: [UUID], to next: [UUID]) {
        var remaining = previous.compactMap { sessions[$0] }
        let reused = remaining.prefix(next.count)
        for surplus in remaining.dropFirst(next.count) { surplus.terminate() }

        sessions.removeAll()
        for (cellID, session) in zip(next, reused) {
            sessions[cellID] = session
        }
        remaining.removeAll()
    }

    /// Coupe toutes les sessions — appelé à la fermeture de la fenêtre.
    func discardAll() {
        for session in sessions.values { session.terminate() }
        sessions.removeAll()
    }
}
