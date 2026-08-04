import Foundation
import SwiftUI

/// État d'une fenêtre : sa grille, ses sessions, le pane focalisé.
///
/// Un workspace par fenêtre ou par onglet, conformément au plan — d'où un état par fenêtre plutôt
/// qu'un singleton d'application.
@MainActor
@Observable
final class AppState {
    private(set) var layout: GridLayout
    let sessions = SessionManager()

    /// Cellule qui reçoit les commandes de menu. Nil juste après une fermeture.
    var focusedCell: UUID?
    /// Cellule affichée seule, le cas échéant.
    private(set) var zoomedCell: UUID?

    init(layout: GridLayout = .single()) {
        self.layout = layout
        focusedCell = layout.cells.first?.id
    }

    /// Cadence de relecture des répertoires courants. Un appel système par pane : assez rare pour
    /// être invisible, assez fréquent pour que l'en-tête suive les `cd`.
    private static let directoryRefreshInterval = Duration.milliseconds(1200)

    @ObservationIgnored
    private var directoryWatcher: Task<Void, Never>?

    /// Ouvre un shell dans chaque cellule encore vide. Appelé à l'ouverture de la fenêtre.
    func bootstrap() {
        for cell in layout.cells where sessions[cell.id] == nil {
            startShell(in: cell.id)
        }
        startDirectoryWatcher()
    }

    /// Ouvre un shell dans une cellule et le relie au focus de la fenêtre.
    func startShell(in cellID: UUID, directory: String? = nil) {
        let session = sessions.startLocalShell(in: cellID, directory: directory)
        session.onActivate = { [weak self] in self?.focusedCell = cellID }
    }

    func shutdown() {
        directoryWatcher?.cancel()
        directoryWatcher = nil
        sessions.discardAll()
    }

    private func startDirectoryWatcher() {
        guard directoryWatcher == nil else { return }
        directoryWatcher = Task { [weak self] in
            while !Task.isCancelled {
                try? await Task.sleep(for: Self.directoryRefreshInterval)
                guard let self else { return }
                for session in sessions.sessions.values { session.refreshWorkingDirectory() }
            }
        }
    }

    // MARK: - Grille

    func split(_ cellID: UUID, axis: GridAxis) {
        guard let result = GridEngine.split(layout, cell: cellID, axis: axis) else { return }
        // Le nouveau pane s'ouvre là où travaillait celui qu'on vient de couper : c'est
        // pratiquement toujours ce qu'on veut, et c'est ce que font tmux et iTerm.
        let inherited = sessions[cellID].flatMap { session in
            session.refreshWorkingDirectory()
            return session.workingDirectory
        }
        layout = result.layout
        startShell(in: result.newCell, directory: inherited)
        focusedCell = result.newCell
        // Une grille qui change sous un pane zoomé serait invisible : on dézoome.
        zoomedCell = nil
        AppLogger.grid.debug("scission \(axis.rawValue, privacy: .public)")
    }

    func close(_ cellID: UUID) {
        switch GridEngine.close(layout, cell: cellID) {
        case let .removed(updated, absorbedBy):
            sessions.discard(cellID)
            layout = updated
            if zoomedCell == cellID { zoomedCell = nil }
            focusedCell = absorbedBy
            sessions[absorbedBy]?.focus()
        case .vacated:
            // Aucun voisin ne partage exactement l'arête : la cellule reste et redevient un
            // lanceur. On coupe quand même le shell, c'est ce que l'utilisateur a demandé.
            sessions.discard(cellID)
            if zoomedCell == cellID { zoomedCell = nil }
        }
    }

    func resize(axis: GridAxis, boundary: Int, delta: Double, minimumExtent: Double, from baseline: GridLayout) {
        layout = GridEngine.resize(
            baseline, axis: axis, boundary: boundary, delta: delta, minimumExtent: minimumExtent
        )
    }

    /// Applique une disposition enregistrée à la fenêtre.
    ///
    /// Les sessions en cours sont réaffectées aux nouvelles cellules dans l'ordre plutôt que
    /// coupées : changer de disposition ne doit pas tuer les shells qui tournent.
    func apply(_ template: GridLayout) {
        sessions.remap(from: layout.cells.map(\.id), to: template.cells.map(\.id))
        layout = template
        zoomedCell = nil
        focusedCell = template.cells.first?.id
        bootstrap()
        if let focusedCell { sessions[focusedCell]?.focus() }
    }

    // MARK: - Focus et zoom

    func moveFocus(_ direction: GridDirection) {
        guard let current = focusedCell,
              let next = GridEngine.neighbour(in: layout, of: current, direction: direction)
        else { return }
        focusedCell = next
        sessions[next]?.focus()
    }

    func focus(_ cellID: UUID) {
        focusedCell = cellID
    }

    func toggleZoom() {
        guard layout.cells.count > 1 else { return }
        zoomedCell = zoomedCell == nil ? focusedCell : nil
    }

    /// Cellules à afficher : toutes, ou la seule cellule zoomée.
    var visibleCells: [GridCell] {
        guard let zoomedCell, let cell = layout[zoomedCell] else { return layout.cells }
        return [cell]
    }

    var isZoomed: Bool { zoomedCell != nil }
}

// MARK: - Commandes de menu

/// Permet aux menus d'atteindre la fenêtre active sans passer par un singleton.
struct FocusedAppStateKey: FocusedValueKey {
    typealias Value = AppState
}

extension FocusedValues {
    var appState: AppState? {
        get { self[FocusedAppStateKey.self] }
        set { self[FocusedAppStateKey.self] = newValue }
    }
}
