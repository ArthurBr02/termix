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
    /// Ce que Termix a à dire, à côté du terminal et jamais dedans.
    let notices = PaneNotices()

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
        session.onUserInput = { [weak self] bytes in
            self?.handleInput(bytes, from: cellID) ?? true
        }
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

    // MARK: - Dépôt de fichiers

    /// Transferts lancés depuis les panes. La file du navigateur est la sienne : ici, on est dans
    /// la fenêtre du terminal, et le retour se fait dans le scrollback du pane concerné.
    let transfers = TransferQueue()

    /// Un service par hôte, gardé le temps de la fenêtre : rouvrir une connexion SFTP à chaque
    /// fichier déposé serait une poignée de main complète par fichier.
    @ObservationIgnored
    private var services: [UUID: SFTPService] = [:]

    /// Cellule attendant que l'utilisateur nomme un dossier de destination, faute d'OSC 7.
    var pendingDrop: PendingDrop?

    struct PendingDrop: Identifiable {
        let id = UUID()
        var cellID: UUID
        var hostName: String
        var paths: [String]
        var destination: String
    }

    /// Dépose des fichiers sur un pane SSH.
    ///
    /// La destination est le répertoire annoncé par l'OSC 7 du pane. Sans lui, on ne devine pas :
    /// écrire dans le mauvais dossier d'un serveur est le genre d'erreur qu'on ne rattrape pas.
    func drop(paths: [String], onto cellID: UUID) {
        guard let session = sessions[cellID], let target = session.kind.target else { return }
        guard let directory = session.reportedDirectory?.path else {
            pendingDrop = PendingDrop(
                cellID: cellID,
                hostName: target.displayName,
                paths: paths,
                destination: "."
            )
            return
        }
        send(paths: paths, to: directory, on: cellID)
    }

    func confirmPendingDrop(_ drop: PendingDrop) {
        pendingDrop = nil
        send(paths: drop.paths, to: drop.destination, on: drop.cellID)
    }

    private func send(paths: [String], to directory: String, on cellID: UUID) {
        guard let session = sessions[cellID], let target = session.kind.target,
              let host = hosts?[target.hostID]
        else { return }

        guard let service = services[host.id] ?? hosts?.sftpService(for: host.id) else {
            notices.post("Fiche inutilisable pour un transfert", kind: .error, in: cellID)
            return
        }
        services[host.id] = service
        let manager = FileManager.default

        for path in paths {
            var isDirectory: ObjCBool = false
            guard manager.fileExists(atPath: path, isDirectory: &isDirectory) else { continue }
            let isFolder = isDirectory.boolValue
            let name = (path as NSString).lastPathComponent
            let destination = directory.hasSuffix("/") ? "\(directory)\(name)" : "\(directory)/\(name)"

            let transfer = transfers.enqueue(
                direction: .upload, name: name, destination: destination
            ) { report in
                if isFolder {
                    try await service.uploadDirectory(from: path, to: destination, progress: report)
                } else {
                    try await service.upload(from: path, to: destination, progress: report)
                }
            }
            let notice = notices.post(
                "Envoi de \(name)",
                kind: .progress,
                in: cellID,
                progress: 0,
                action: .cancelTransfer(transfer.id)
            )
            watch(transfer, notice: notice, in: cellID)
        }
    }

    /// Le résultat revient dans le scrollback : c'est là que l'utilisateur regarde, et le message
    /// reste à sa place chronologique.
    private func watch(_ transfer: TransferQueue.Transfer, notice: UUID, in cellID: UUID) {
        Task { [weak self] in
            while transfer.state == .running {
                self?.notices.update(notice, in: cellID, progress: transfer.progress)
                try? await Task.sleep(for: .milliseconds(200))
            }
            guard let self else { return }
            let name = transfer.name
            switch transfer.state {
            case .finished:
                notices.update(
                    notice, in: cellID, message: "\(name) envoyé", kind: .success,
                    progress: .some(nil), action: .some(nil)
                )
            case .cancelled:
                notices.dismiss(notice, in: cellID)
            case let .failed(reason):
                notices.update(
                    notice, in: cellID, message: "Envoi de \(name) impossible : \(reason)",
                    kind: .error, progress: .some(nil), action: .some(nil)
                )
            default:
                notices.dismiss(notice, in: cellID)
            }
        }
    }

    // MARK: - Diffusion de la saisie et garde-fou

    /// Le groupe de panes qui reçoivent ce qu'on tape ailleurs.
    let broadcaster = InputBroadcaster()

    /// Motifs jugés dangereux. Viennent des réglages, qui les chargent au lancement.
    var dangerRules: [DangerRule] = DangerRule.builtIn

    /// Ligne en cours de frappe dans chaque pane, reconstituée à partir des octets tapés.
    @ObservationIgnored
    private var typedLines: [UUID: TypedLine] = [:]

    /// Une frappe retenue, en attente d'un avis.
    struct PendingCommand: Identifiable {
        let id = UUID()
        var origin: UUID
        var targets: [UUID]
        var line: String
        var match: DangerGuard.Match
        /// Les octets exacts qui ont été retenus, rejoués tels quels après confirmation.
        var payload: [UInt8]
        /// Machines qui exécuteraient la commande, nommées dans la demande.
        var machines: [String]
    }

    var pendingCommand: PendingCommand?

    /// Un groupe d'écoute qui toucherait un hôte de production, en attente d'un avis.
    struct PendingBroadcast: Identifiable {
        let id = UUID()
        var cells: [UUID]
        var productionNames: [String]
        var paneCount: Int
    }

    var pendingBroadcast: PendingBroadcast?

    /// Décide du sort de ce que l'utilisateur vient de taper dans un pane.
    private func handleInput(_ bytes: ArraySlice<UInt8>, from cellID: UUID) -> Bool {
        // Échap quitte le mode diffusion. Le coût est assumé : tant que la diffusion est active,
        // Échap ne parvient plus au programme distant. C'est le prix d'une sortie qu'on peut
        // atteindre sans réfléchir quand on réalise que la frappe part sur quatre machines.
        if broadcaster.contains(cellID), bytes.count == 1, bytes.first == 0x1b {
            broadcaster.stop()
            notices.post("Diffusion arrêtée", kind: .info, in: cellID)
            return false
        }

        let targets = broadcaster.targets(from: cellID)

        var line = typedLines[cellID] ?? TypedLine()
        let restored = line
        let completed = line.consume(bytes)

        if let danger = firstDanger(in: completed, over: [cellID] + targets) {
            // Le tampon est remis dans l'état d'avant la validation : la ligne est toujours au
            // prompt, et un second Entrée doit reposer la question plutôt que de passer.
            typedLines[cellID] = restored
            pendingCommand = PendingCommand(
                origin: cellID,
                targets: targets,
                line: danger.line,
                match: danger.match,
                payload: Array(bytes),
                machines: ([cellID] + targets).compactMap(machineName)
            )
            return false
        }

        typedLines[cellID] = line
        for target in targets { sessions[target]?.forward(bytes) }
        return true
    }

    /// Première ligne dangereuse parmi celles qui viennent d'être validées.
    ///
    /// Le contrôle ne s'applique qu'aux machines marquées production : ailleurs, une confirmation
    /// à chaque `rm -rf` deviendrait un réflexe qu'on valide sans lire — donc inutile le jour où
    /// elle compte.
    private func firstDanger(
        in lines: [String], over cells: [UUID]
    ) -> (line: String, match: DangerGuard.Match)? {
        guard cells.contains(where: isProduction) else { return nil }
        let guardian = DangerGuard(rules: dangerRules)
        for line in lines {
            if let match = guardian.evaluate(line) { return (line, match) }
        }
        return nil
    }

    func isProduction(_ cellID: UUID) -> Bool {
        guard let hostID = sessions[cellID]?.kind.target?.hostID else { return false }
        return hosts?[hostID]?.isProduction ?? false
    }

    /// Nom de la machine d'un pane, « ce Mac » pour un shell local.
    private func machineName(_ cellID: UUID) -> String? {
        guard let session = sessions[cellID] else { return nil }
        return session.kind.target?.displayName ?? "ce Mac"
    }

    /// Rejoue la frappe retenue, sur le pane d'origine et sur le groupe d'écoute.
    func confirmPendingCommand() {
        guard let pending = pendingCommand else { return }
        pendingCommand = nil
        let bytes = pending.payload[...]
        sessions[pending.origin]?.forward(bytes)
        for target in pending.targets { sessions[target]?.forward(bytes) }
        typedLines[pending.origin] = TypedLine()
        focusSoon(pending.origin)
    }

    /// Abandonne l'envoi. La ligne reste au prompt : elle se corrige ou s'efface, personne n'a
    /// besoin de la retaper.
    func cancelPendingCommand() {
        guard let pending = pendingCommand else { return }
        pendingCommand = nil
        focusSoon(pending.origin)
    }

    /// Ajoute ou retire un pane du groupe d'écoute.
    func toggleBroadcast(_ cellID: UUID) {
        var next = broadcaster.members
        if next.contains(cellID) { next.remove(cellID) } else { next.insert(cellID) }
        request(broadcast: next)
    }

    /// Met tous les panes de la fenêtre en écoute, ou arrête la diffusion si elle tourne déjà.
    func toggleBroadcastToAll() {
        if broadcaster.isActive {
            broadcaster.stop()
            return
        }
        request(broadcast: Set(layout.cells.map(\.id).filter { sessions[$0] != nil }))
    }

    func stopBroadcast() {
        broadcaster.stop()
    }

    /// Ouvre le groupe, en demandant d'abord si un hôte de production s'y trouve.
    private func request(broadcast cells: Set<UUID>) {
        let productionNames = cells.filter(isProduction).compactMap(machineName).sorted()
        // Déjà confirmé : le groupe actif contient déjà de la production, la question a été posée.
        let alreadyConfirmed = broadcaster.isActive && broadcaster.members.contains(where: isProduction)

        guard cells.count > 1, !productionNames.isEmpty, !alreadyConfirmed else {
            broadcaster.set(cells)
            return
        }
        pendingBroadcast = PendingBroadcast(
            cells: Array(cells), productionNames: productionNames, paneCount: cells.count
        )
    }

    func confirmPendingBroadcast() {
        guard let pending = pendingBroadcast else { return }
        pendingBroadcast = nil
        broadcaster.set(pending.cells)
    }

    func cancelPendingBroadcast() {
        pendingBroadcast = nil
    }

    // MARK: - Snippets

    /// Où part un snippet.
    enum SnippetDestination: String, CaseIterable, Identifiable {
        case focused
        case broadcastGroup
        case allPanes

        var id: String { rawValue }

        var label: String {
            switch self {
            case .focused: "Pane focalisé"
            case .broadcastGroup: "Groupe d'écoute"
            case .allPanes: "Tous les panes"
            }
        }
    }

    /// Snippet en attente de ses variables, ou d'un choix de destination.
    var pendingSnippet: Snippet?
    /// La palette est ouverte.
    var isShowingPalette = false

    func requestSnippet(_ snippet: Snippet) {
        isShowingPalette = false
        pendingSnippet = snippet
    }

    func dismissSnippet() {
        pendingSnippet = nil
    }

    /// Compose la commande et l'envoie aux panes visés.
    func run(_ snippet: Snippet, values: [String: String], to destination: SnippetDestination) {
        pendingSnippet = nil
        let command = SnippetTemplate.render(snippet.body, with: values)
        let cells = self.cells(for: destination)
        guard !cells.isEmpty else { return }

        // Une commande seulement déposée au prompt n'exécute rien : le contrôle se fait à la
        // validation, par le même chemin que la frappe manuelle.
        if snippet.sendsImmediately, let danger = firstDanger(in: [command], over: cells) {
            pendingCommand = PendingCommand(
                origin: cells[0],
                targets: Array(cells.dropFirst()),
                line: command,
                match: danger.match,
                payload: Array((command + "\r").utf8),
                machines: cells.compactMap(machineName)
            )
            return
        }

        let payload = Array((snippet.sendsImmediately ? command + "\r" : command).utf8)
        for cell in cells { sessions[cell]?.forward(payload[...]) }
        if let first = cells.first { focusSoon(first) }
    }

    func cells(for destination: SnippetDestination) -> [UUID] {
        switch destination {
        case .focused:
            [focusedCell].compactMap { $0 }.filter { sessions[$0] != nil }
        case .broadcastGroup:
            layout.cells.map(\.id).filter { broadcaster.members.contains($0) && sessions[$0] != nil }
        case .allPanes:
            layout.cells.map(\.id).filter { sessions[$0] != nil }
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
            notices.post("Session \(name) terminée", kind: .info, in: cellID)
            reconnectAttempts[cellID] = nil
            return
        }

        // Une session qui a tenu un moment avant de tomber part d'un compteur neuf : c'est une
        // coupure réseau, pas un serveur qui refuse obstinément la connexion.
        if Date().timeIntervalSince(session.startedAt) > Self.successfulConnectionThreshold {
            reconnectAttempts[cellID] = nil
        }

        guard (reconnectAttempts[cellID] ?? 0) < Self.maximumFailedAttempts else {
            notices.post(
                "\(name) reste injoignable après \(Self.maximumFailedAttempts) tentatives",
                kind: .error,
                in: cellID,
                action: .reconnectNow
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

        notices.post(
            "Connexion à \(name) perdue. Nouvelle tentative dans \(Int(delay)) s",
            kind: .warning,
            in: cellID,
            action: .cancelReconnect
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

        // Retrouver le répertoire où la session travaillait, quand l'hôte nous l'a annoncé par
        // OSC 7. Le `cd` voyage dans la commande distante plutôt que d'être tapé après coup : il
        // ne risque donc pas d'atterrir dans une invite de mot de passe.
        let directory = session.reportedDirectory?.path
        var arguments: [String]?
        if let directory, let hosts,
           case let .success(resumed) = hosts.target(for: target.hostID, initialDirectory: directory) {
            arguments = resumed.arguments
            notices.post(
                "Reconnexion à \(target.displayName), retour dans \(directory)…",
                kind: .info, in: cellID
            )
        } else {
            notices.post("Reconnexion à \(target.displayName)…", kind: .info, in: cellID)
        }
        session.restart(arguments: arguments)
    }

    /// Annule un transfert depuis son toast.
    func cancelTransfer(_ id: UUID) {
        guard let transfer = transfers.transfers.first(where: { $0.id == id }) else { return }
        transfers.cancel(transfer)
    }

    /// Annule la reconnexion d'un pane : la cellule reste, avec son lanceur.
    func cancelReconnect(_ cellID: UUID) {
        reconnectTasks[cellID]?.cancel()
        reconnectTasks[cellID] = nil
        reconnectAttempts[cellID] = nil
        reconnecting.remove(cellID)
        notices.post("Reconnexion annulée", kind: .info, in: cellID)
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
        notices.clear(cellID)
        broadcaster.forget(cellID)
        typedLines[cellID] = nil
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
        // Les cellules changent d'identifiant : un groupe d'écoute survivant viserait des panes
        // qui n'existent plus, ou pire, d'autres panes.
        broadcaster.stop()
        typedLines.removeAll()
        sessions.remap(from: layout.cells.map(\.id), to: template.cells.map(\.id))
        layout = template
        zoomedCell = nil
        orphans.removeAll()
        focusedCell = template.cells.first?.id
        bootstrap()
        if let focusedCell { sessions[focusedCell]?.focus() }
    }

    // MARK: - Workspaces

    /// Workspace actuellement ouvert dans la fenêtre, s'il y en a un.
    private(set) var workspace: Workspace?

    /// Cellules dont le contenu enregistré n'a pas pu être rouvert : l'hôte a disparu depuis.
    ///
    /// On ne supprime pas la cellule et on ne la remplace pas par un shell local en silence : le
    /// pane affiche l'hôte manquant et propose de le réassigner.
    private(set) var orphans: [UUID: PaneSpec] = [:]

    var workspaceName: String { workspace?.name ?? "Termix" }

    /// Photographie de la fenêtre : la grille et ce qui tourne dans chaque cellule.
    func captureWorkspace(named name: String, reusing existing: Workspace? = nil) -> Workspace {
        var assignments: [PaneAssignment] = []
        for cell in layout.cells {
            // Une cellule vidée reste vide au rechargement : la restaurer en shell local
            // inventerait une intention que l'utilisateur n'a pas eue.
            guard let session = sessions[cell.id] else {
                if let orphan = orphans[cell.id] {
                    assignments.append(PaneAssignment(cellID: cell.id, spec: orphan))
                }
                continue
            }
            let spec = switch session.kind {
            case .localShell:
                PaneSpec(
                    content: .localShell,
                    workingDirectory: session.workingDirectory ?? session.startDirectory
                )
            case let .ssh(target):
                PaneSpec(content: .ssh(hostID: target.hostID))
            }
            assignments.append(PaneAssignment(cellID: cell.id, spec: spec))
        }

        return Workspace(
            id: existing?.id ?? UUID(),
            name: name,
            layout: layout,
            assignments: assignments,
            lastOpened: Date()
        )
    }

    /// Rouvre un workspace : la grille, puis le contenu de chaque cellule.
    func open(_ workspace: Workspace) {
        broadcaster.stop()
        typedLines.removeAll()
        sessions.discardAll()
        for task in reconnectTasks.values { task.cancel() }
        reconnectTasks.removeAll()
        reconnectAttempts.removeAll()
        reconnecting.removeAll()
        orphans.removeAll()

        self.workspace = workspace
        layout = workspace.layout
        zoomedCell = nil
        focusedCell = workspace.layout.cells.first?.id

        for cell in workspace.layout.cells {
            guard let spec = workspace.spec(for: cell.id) else { continue }
            restore(spec, in: cell.id)
        }
        startDirectoryWatcher()
        observeWake()
        if let focusedCell { sessions[focusedCell]?.focus() }
    }

    private func restore(_ spec: PaneSpec, in cellID: UUID) {
        switch spec.content {
        case .localShell:
            start(.localShell, in: cellID, directory: spec.workingDirectory)
        case let .ssh(hostID):
            guard let target = resolveTarget(hostID) else {
                orphans[cellID] = spec
                return
            }
            start(.ssh(target), in: cellID)
        }
        for command in spec.startupCommands {
            sessions[cellID]?.send(line: command)
        }
    }

    /// Note qu'un workspace vient d'être enregistré depuis cette fenêtre.
    ///
    /// La fenêtre prend le nom du workspace sans rouvrir les sessions : elles tournent déjà, ce
    /// sont elles qu'on vient de photographier.
    func adopt(_ workspace: Workspace) {
        self.workspace = workspace
    }

    /// Remplace un pane orphelin par un hôte existant.
    func reassignOrphan(_ cellID: UUID, to hostID: UUID) {
        orphans[cellID] = nil
        openHost(hostID, in: cellID)
    }

    /// Abandonne un pane orphelin au profit d'un shell local.
    func abandonOrphan(_ cellID: UUID) {
        orphans[cellID] = nil
        startShell(in: cellID)
        focusSoon(cellID)
    }

    /// Hôtes auxquels un pane est actuellement connecté, orphelins compris.
    var liveHostIDs: Set<UUID> {
        var result = Set(sessions.sessions.values.compactMap { $0.kind.target?.hostID })
        for cellID in orphans.keys {
            if let hostID = orphanHostID(cellID) { result.insert(hostID) }
        }
        return result
    }

    /// Nom de l'hôte manquant d'un pane orphelin, pour l'afficher.
    func orphanHostID(_ cellID: UUID) -> UUID? {
        guard case let .ssh(hostID) = orphans[cellID]?.content else { return nil }
        return hostID
    }

    // MARK: - Intégration shell distante

    /// Nom de la session distante focalisée, `nil` si le pane est local ou vide.
    var focusedRemoteSessionName: String? {
        guard let focusedCell else { return nil }
        return sessions[focusedCell]?.kind.target?.displayName
    }

    /// Demande d'ouverture de la feuille d'intégration shell, honorée par la fenêtre.
    private(set) var shellIntegrationRequest: String?

    func requestShellIntegration() {
        shellIntegrationRequest = focusedRemoteSessionName
    }

    func dismissShellIntegration() {
        shellIntegrationRequest = nil
    }

    /// Insère du texte dans le pane focalisé, sans le valider.
    func insertInFocusedPane(_ text: String) {
        guard let focusedCell else { return }
        sessions[focusedCell]?.insert(text: text)
        focusSoon(focusedCell)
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
