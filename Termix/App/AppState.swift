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

    /// Hôtes connus, pour dater les connexions. Optionnel afin que l'état reste constructible en
    /// aperçu SwiftUI sans monter tout le magasin.
    @ObservationIgnored
    var hosts: HostStore?

    init(layout: GridLayout = .single(), hosts: HostStore? = nil) {
        self.layout = layout
        self.hosts = hosts
        focusedCell = layout.cells.first?.id
    }

    /// Cadence de relecture des répertoires courants. Un appel système par pane : assez rare pour
    /// être invisible, assez fréquent pour que l'en-tête suive les `cd`.
    private static let directoryRefreshInterval = Duration.milliseconds(1200)

    /// Délais de reconnexion, en secondes. Croissance exponentielle plafonnée : au-delà, on
    /// harcèlerait un serveur qui a de bonnes raisons de ne pas répondre.
    private static let reconnectDelays: [Double] = [1, 2, 4, 8, 15, 30]

    /// Durée au-delà de laquelle une session est considérée comme ayant réellement abouti, ce qui
    /// remet le compteur de tentatives à zéro.
    private static let successfulConnectionThreshold: TimeInterval = 20

    /// Nombre d'essais avant d'abandonner une connexion **qui n'a jamais abouti**.
    ///
    /// Une coupure réseau mérite qu'on insiste : la machine finira par revenir. Une fiche fausse ou
    /// un serveur qui refuse, non — s'acharner masque l'erreur derrière un défilement sans fin, et
    /// l'utilisateur a besoin de lire ce que `ssh` a répondu.
    private static let maximumFailedAttempts = 5

    @ObservationIgnored
    private var directoryWatcher: Task<Void, Never>?
    @ObservationIgnored
    private var reconnectTasks: [UUID: Task<Void, Never>] = [:]
    @ObservationIgnored
    private var reconnectAttempts: [UUID: Int] = [:]
    @ObservationIgnored
    private var wakeObserver: (any NSObjectProtocol)?

    /// Panes en attente de reconnexion, pour l'affichage.
    private(set) var reconnecting: Set<UUID> = []

    /// Ouvre un shell dans chaque cellule encore vide. Appelé à l'ouverture de la fenêtre.
    func bootstrap() {
        for cell in layout.cells where sessions[cell.id] == nil {
            startShell(in: cell.id)
        }
        startDirectoryWatcher()
        observeWake()
    }

    /// Ouvre un shell local dans une cellule.
    func startShell(in cellID: UUID, directory: String? = nil) {
        start(.localShell, in: cellID, directory: directory)
    }

    /// Ouvre une session dans une cellule et la relie au focus et à la reconnexion de la fenêtre.
    func start(_ kind: PaneKind, in cellID: UUID, directory: String? = nil) {
        let session = sessions.start(kind, in: cellID, directory: directory)
        session.onActivate = { [weak self] in self?.focusedCell = cellID }
        session.onExit = { [weak self, weak session] code in
            // Remplacer la session d'une cellule tue l'ancienne, dont la sortie arrive après coup.
            // Sans cette vérification d'identité, cette agonie ferait programmer une reconnexion
            // pour la session qui vient tout juste de prendre sa place et se porte très bien.
            guard let self, let session, sessions[cellID] === session else { return }
            handleExit(of: cellID, code: code)
        }
        if let target = kind.target {
            Task { await hosts?.markConnected(target.hostID) }
        }
    }

    // MARK: - Hôtes

    /// Dernière erreur de préparation d'une connexion, à présenter à l'utilisateur.
    private(set) var lastConnectionError: String?

    /// Ouvre un hôte dans un pane, celui qui a le focus par défaut.
    func openHost(_ hostID: UUID, in cellID: UUID? = nil) {
        guard let cell = cellID ?? focusedCell ?? layout.cells.first?.id,
              let target = resolveTarget(hostID)
        else { return }
        start(.ssh(target), in: cell)
        focusSoon(cell)
    }

    /// Scinde le pane focalisé et ouvre l'hôte dans la moitié créée.
    func openHostInNewPane(_ hostID: UUID) {
        guard let cell = focusedCell ?? layout.cells.first?.id,
              let target = resolveTarget(hostID),
              let result = GridEngine.split(layout, cell: cell, axis: .columns)
        else { return }
        layout = result.layout
        zoomedCell = nil
        start(.ssh(target), in: result.newCell)
        focusedCell = result.newCell
        focusSoon(result.newCell)
    }

    /// Construit la cible d'une connexion, ou retient l'erreur pour l'afficher.
    ///
    /// Mieux vaut un message explicite qu'un pane qui s'ouvre sur un `ssh` refusant de démarrer :
    /// une fiche incomplète ou un rebond circulaire se disent en français, pas en code de sortie.
    private func resolveTarget(_ hostID: UUID) -> SSHTarget? {
        guard let hosts else { return nil }
        switch hosts.target(for: hostID) {
        case let .success(target):
            lastConnectionError = nil
            return target
        case let .failure(error):
            lastConnectionError = String(describing: error)
            AppLogger.ssh.error("connexion impossible : \(String(describing: error))")
            return nil
        }
    }

    /// Donne le focus au terminal une fois AppKit revenu au repos.
    ///
    /// Un clic dans la barre latérale fait d'elle le premier répondant *après* l'exécution de
    /// l'action du bouton : réclamer le focus tout de suite se ferait écraser, et les frappes
    /// suivantes partiraient dans la liste au lieu du terminal.
    private func focusSoon(_ cellID: UUID) {
        DispatchQueue.main.async { [weak self] in
            self?.sessions[cellID]?.focus()
        }
    }

    func shutdown() {
        directoryWatcher?.cancel()
        directoryWatcher = nil
        for task in reconnectTasks.values { task.cancel() }
        reconnectTasks.removeAll()
        if let wakeObserver {
            NSWorkspace.shared.notificationCenter.removeObserver(wakeObserver)
        }
        wakeObserver = nil
        sessions.discardAll()
    }

    // MARK: - Reconnexion

    /// Décide quoi faire quand un processus de pane s'arrête.
    private func handleExit(of cellID: UUID, code: Int32?) {
        guard let session = sessions[cellID], let target = session.kind.target else { return }
        let name = target.displayName

        // Sortie propre : l'utilisateur a tapé `exit` ou fermé la session côté serveur. On ne
        // relance pas dans son dos — seule une coupure justifie une reconnexion automatique.
        guard code != 0 else {
            session.announce("Session \(name) terminée.")
            reconnectAttempts[cellID] = nil
            return
        }

        // Une session qui a tenu un moment avant de tomber part d'un compteur neuf : c'est une
        // coupure réseau, pas un serveur qui refuse obstinément la connexion.
        if Date().timeIntervalSince(session.startedAt) > Self.successfulConnectionThreshold {
            reconnectAttempts[cellID] = nil
        }

        guard (reconnectAttempts[cellID] ?? 0) < Self.maximumFailedAttempts else {
            session.announce(
                "\(name) reste injoignable après \(Self.maximumFailedAttempts) tentatives. "
                    + "Corrigez la fiche, ou relancez avec « Reconnecter maintenant »."
            )
            reconnecting.insert(cellID)
            reconnectAttempts[cellID] = nil
            return
        }
        scheduleReconnect(cellID: cellID, name: name)
    }

    private func scheduleReconnect(cellID: UUID, name: String) {
        reconnectTasks[cellID]?.cancel()

        let attempt = (reconnectAttempts[cellID] ?? 0)
        reconnectAttempts[cellID] = attempt + 1
        let delay = Self.reconnectDelays[min(attempt, Self.reconnectDelays.count - 1)]

        sessions[cellID]?.announce(
            "Connexion à \(name) perdue. Nouvelle tentative dans \(Int(delay)) s."
        )
        reconnecting.insert(cellID)

        reconnectTasks[cellID] = Task { [weak self] in
            try? await Task.sleep(for: .seconds(delay))
            guard !Task.isCancelled, let self else { return }
            reconnectNow(cellID)
        }
    }

    /// Relance immédiatement une session en attente, sans attendre la fin du délai.
    func reconnectNow(_ cellID: UUID) {
        reconnectTasks[cellID]?.cancel()
        reconnectTasks[cellID] = nil
        reconnecting.remove(cellID)
        guard let session = sessions[cellID], let target = session.kind.target else { return }
        session.announce("Reconnexion à \(target.displayName)…")
        session.restart()
    }

    /// Annule la reconnexion d'un pane : la cellule reste, avec son lanceur.
    func cancelReconnect(_ cellID: UUID) {
        reconnectTasks[cellID]?.cancel()
        reconnectTasks[cellID] = nil
        reconnectAttempts[cellID] = nil
        reconnecting.remove(cellID)
        sessions[cellID]?.announce("Reconnexion annulée.")
    }

    /// Au réveil du Mac, toutes les sessions SSH sont mortes et les délais en cours n'ont plus de
    /// sens : le réseau vient de revenir, autant réessayer tout de suite.
    private func observeWake() {
        guard wakeObserver == nil else { return }
        wakeObserver = NSWorkspace.shared.notificationCenter.addObserver(
            forName: NSWorkspace.didWakeNotification, object: nil, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self else { return }
                AppLogger.ssh.debug("réveil du Mac : reconnexion des panes en attente")
                for cellID in self.reconnecting { self.reconnectNow(cellID) }
            }
        }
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
        reconnectTasks[cellID]?.cancel()
        reconnectTasks[cellID] = nil
        reconnectAttempts[cellID] = nil
        reconnecting.remove(cellID)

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
