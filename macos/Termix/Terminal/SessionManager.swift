import Foundation

/// Associe une session à chaque cellule de la grille.
///
/// Une cellule sans session n'est pas une anomalie : c'est une cellule vidée par une fermeture que
/// la géométrie n'a pas permis d'absorber, et le pane y affiche un lanceur.
@MainActor
@Observable
final class SessionManager {
    private(set) var sessions: [UUID: TerminalSession] = [:]

    /// Comportement de ⌥, appliqué aux sessions ouvertes comme à celles qui suivront.
    var optionAsMeta = true {
        didSet {
            for session in sessions.values { session.optionAsMeta = optionAsMeta }
        }
    }

    subscript(cellID: UUID) -> TerminalSession? { sessions[cellID] }

    /// Ouvre une session dans une cellule. Si elle en a déjà une du même genre **qui tourne**, la
    /// conserve ; sinon l'ancienne est coupée et remplacée.
    ///
    /// Le « qui tourne » est essentiel : une session terminée doit être remplacée, sans quoi
    /// recliquer sur un hôte dont la connexion est tombée ne ferait strictement rien.
    @discardableResult
    func start(_ kind: PaneKind, in cellID: UUID, directory: String? = nil) -> TerminalSession {
        if let existing = sessions[cellID] {
            if existing.kind == kind, existing.state == .running { return existing }
            existing.terminate()
        }
        let session = TerminalSession(kind: kind)
        session.optionAsMeta = optionAsMeta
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
    /// l'ancienne, et une session sans cellule serait un processus invisible impossible à fermer.
    func remap(from previous: [UUID], to next: [UUID]) {
        let carried = previous.compactMap { sessions[$0] }
        for surplus in carried.dropFirst(next.count) { surplus.terminate() }

        sessions.removeAll()
        for (cellID, session) in zip(next, carried.prefix(next.count)) {
            sessions[cellID] = session
        }
    }

    /// Coupe toutes les sessions — appelé à la fermeture de la fenêtre.
    func discardAll() {
        for session in sessions.values { session.terminate() }
        sessions.removeAll()
    }
}
