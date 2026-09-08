import AppKit
import Foundation
import SwiftTerm

/// Ce qu'un pane exécute.
enum PaneKind: Equatable, Hashable, Sendable {
    case localShell
    /// Session SSH vers un hôte de Termix, avec sa ligne de commande déjà construite.
    case ssh(SSHTarget)

    var target: SSHTarget? {
        if case let .ssh(target) = self { return target }
        return nil
    }
}

/// Une session de terminal : un PTY, son émulateur, et ce qu'on en sait.
///
/// La `NSView` est détenue par la session, pas par la vue SwiftUI : SwiftUI reconstruit ses vues à
/// la moindre mutation d'état, et recréer le terminal tuerait le processus à chaque affichage.
@MainActor
@Observable
final class TerminalSession: Identifiable {
    enum State: Equatable, Sendable {
        case idle
        case running
        /// Le processus s'est terminé. `code` est nil quand l'erreur vient des entrées/sorties.
        case exited(code: Int32?)
    }

    let id = UUID()
    let kind: PaneKind

    @ObservationIgnored
    let view = TermixTerminalView(frame: .zero)

    /// Titre annoncé par le shell (OSC 0/2).
    private(set) var reportedTitle: String?
    /// Répertoire annoncé par un OSC 7. Seule source possible pour une session distante.
    private(set) var reportedDirectory: HostDirectory?
    /// Répertoire du shell lu dans le noyau. N'a de sens que pour une session locale.
    private(set) var workingDirectory: String?
    private(set) var state: State = .idle
    /// Répertoire de démarrage, mémorisé pour relancer la session au même endroit.
    private(set) var startDirectory: String?
    /// Date du dernier démarrage, pour distinguer une coupure d'un serveur qui refuse la connexion.
    private(set) var startedAt = Date.distantPast

    /// Invoqué quand l'utilisateur clique dans le terminal, pour que la fenêtre déplace son focus.
    @ObservationIgnored
    var onActivate: (() -> Void)?
    /// Invoqué quand le processus se termine, pour que la fenêtre décide d'une reconnexion.
    @ObservationIgnored
    var onExit: ((Int32?) -> Void)?
    /// Invoqué avec ce que l'utilisateur tape. Renvoyer `false` retient la frappe.
    @ObservationIgnored
    var onUserInput: ((ArraySlice<UInt8>) -> Bool)?

    /// Ce qu'affiche l'en-tête du pane : le répertoire courant, plus parlant dans une grille que le
    /// titre `user@machine` que posent la plupart des shells.
    var displayTitle: String {
        switch kind {
        case .localShell:
            if let path = workingDirectory ?? reportedDirectory?.path { return Self.abbreviate(path) }
            if let reportedTitle, !reportedTitle.isEmpty { return reportedTitle }
            return "shell"
        case let .ssh(target):
            guard let path = reportedDirectory?.path else { return target.displayName }
            return "\(target.displayName) : \(Self.abbreviate(path))"
        }
    }

    /// Chemin complet, pour l'infobulle de l'en-tête.
    var displayPath: String? {
        switch kind {
        case .localShell: workingDirectory ?? reportedDirectory?.path
        case .ssh: reportedDirectory?.path
        }
    }

    var isRemote: Bool { kind.target != nil }

    /// Vrai quand ⌥ part en ESC vers le processus, faux quand macOS compose le caractère.
    var optionAsMeta: Bool {
        get { view.optionAsMetaKey }
        set { view.optionAsMetaKey = newValue }
    }

    @ObservationIgnored
    private var wantsFocus = false
    @ObservationIgnored
    private var overrideArguments: [String]?

    init(kind: PaneKind = .localShell) {
        self.kind = kind
        view.processDelegate = self
        view.onMouseDown = { [weak self] in self?.onActivate?() }
        view.onAttachToWindow = { [weak self] in self?.applyPendingFocus() }
        view.onUserInput = { [weak self] bytes in self?.onUserInput?(bytes) ?? true }
    }

    /// Lance le processus du pane. Sans effet s'il tourne déjà.
    ///
    /// - Parameter directory: répertoire de départ d'un shell local ; le dossier personnel par
    ///   défaut, car une app lancée depuis le Finder hérite de `/` comme répertoire courant.
    func start(in directory: String? = nil) {
        guard state != .running else { return }
        state = .running
        startDirectory = directory ?? startDirectory
        startedAt = Date()

        let home = FileManager.default.homeDirectoryForCurrentUser.path
        switch kind {
        case .localShell:
            let shell = Self.loginShell()
            // Le tiret devant argv[0] est ce qui fait un shell de connexion : sans lui, ni
            // `.zprofile` ni le PATH construit par `path_helper` ne sont chargés quand l'app est
            // lancée depuis le Finder, et l'utilisateur perd la moitié de ses commandes.
            view.startProcess(
                executable: shell,
                args: [],
                environment: Self.environment(),
                execName: "-" + (shell as NSString).lastPathComponent,
                currentDirectory: startDirectory ?? home
            )

        case let .ssh(target):
            // `/usr/bin/ssh` et pas une bibliothèque : ssh-agent, FIDO et 2FA fonctionnent dès le
            // premier jour. Les options viennent de la fiche d'hôte, passées en clair sur la ligne
            // de commande — Termix ne déclare rien dans `~/.ssh/config` et n'a pas d'alias à y
            // faire résoudre. Les réglages globaux de l'utilisateur (agent, chiffrements,
            // keepalive) continuent de s'appliquer comme pour n'importe quel `ssh`.
            view.startProcess(
                executable: SSHCommandBuilder.executable,
                args: overrideArguments ?? target.arguments,
                environment: Self.environment(),
                execName: nil,
                currentDirectory: home
            )
            overrideArguments = nil
        }
    }

    func terminate() {
        guard state == .running else { return }
        view.terminate()
    }

    /// Relance le processus après une sortie, sans effacer le scrollback.
    ///
    /// - Parameter arguments: remplace ceux de la cible pour ce démarrage seulement. Sert à
    ///   rejouer un `cd` vers le répertoire perdu, sans changer l'identité de la session — ce qui
    ///   recréerait la vue et effacerait tout ce que l'utilisateur avait à l'écran.
    func restart(arguments: [String]? = nil) {
        guard case .exited = state else { return }
        state = .idle
        overrideArguments = arguments
        start()
    }

    /// Donne le focus clavier au terminal.
    ///
    /// La demande est mémorisée : si la vue n'est pas encore dans une fenêtre — cas systématique
    /// juste après la création d'une session, SwiftUI n'insérant la `NSView` qu'au cycle suivant —
    /// elle sera honorée dès l'insertion.
    func focus() {
        wantsFocus = true
        applyPendingFocus()
    }

    private func applyPendingFocus() {
        guard wantsFocus, let window = view.window else { return }
        window.makeFirstResponder(view)
        wantsFocus = false
    }

    func showFindBar() {
        view.showFindBar()
    }

    /// Envoie du texte au processus, terminé par un retour chariot.
    func send(line: String) {
        view.forward(text: line + "\r")
    }

    /// Insère du texte sans le valider : l'utilisateur voit la commande et décide de l'exécuter.
    func insert(text: String) {
        view.forward(text: text)
    }

    /// Rejoue des octets tels quels — copie d'une diffusion, ou frappe retenue puis confirmée.
    func forward(_ bytes: ArraySlice<UInt8>) {
        view.forward(bytes)
    }

    /// Relit le répertoire du shell dans le noyau.
    ///
    /// Appelé à intervalle régulier par la fenêtre : `cd` ne produit aucun signal observable, et
    /// interroger le noyau coûte un appel système par pane. Sans objet pour une session distante,
    /// où le pid local est celui de `ssh` et son répertoire ne veut rien dire.
    func refreshWorkingDirectory() {
        guard state == .running, !isRemote else { return }
        let path = ProcessDirectory.current(of: view.process.shellPid)
        if path != workingDirectory { workingDirectory = path }
    }

    // MARK: - Environnement

    private static func loginShell() -> String {
        if let shell = ProcessInfo.processInfo.environment["SHELL"], !shell.isEmpty {
            return shell
        }
        // Lancée depuis le Finder, l'app n'hérite pas toujours de SHELL ; la fiche utilisateur du
        // système fait alors autorité.
        if let entry = getpwuid(getuid()), let shell = entry.pointee.pw_shell {
            let path = String(cString: shell)
            if !path.isEmpty { return path }
        }
        return "/bin/zsh"
    }

    private static func environment() -> [String] {
        var environment = ProcessInfo.processInfo.environment
        environment["TERM"] = "xterm-256color"
        environment["COLORTERM"] = "truecolor"
        environment["TERM_PROGRAM"] = "Termix"
        environment["TERM_PROGRAM_VERSION"] =
            Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0"
        // Hérité du Terminal.app qui aurait lancé Termix : le laisser tromperait les scripts qui
        // s'en servent pour identifier leur session.
        environment.removeValue(forKey: "TERM_SESSION_ID")

        if environment["LANG"] == nil, environment["LC_ALL"] == nil {
            // Sans locale UTF-8, les accents et les caractères de dessin de boîte cassent.
            let identifier = Locale.current.identifier
            environment["LANG"] = identifier.isEmpty ? "en_US.UTF-8" : "\(identifier).UTF-8"
        }

        return environment.map { "\($0.key)=\($0.value)" }
    }

    private static func abbreviate(_ path: String) -> String {
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        if path == home { return "~" }
        return (path as NSString).lastPathComponent
    }
}

// MARK: - Retours de SwiftTerm

// Les rappels arrivent sur la file principale : `LocalProcess` est construit sans file explicite
// par `LocalProcessTerminalView`, ce qui lui fait prendre `DispatchQueue.main`. Le protocole de
// SwiftTerm n'est pas isolé, d'où la conformité `nonisolated` et le `assumeIsolated` — qui vérifie
// l'hypothèse à l'exécution au lieu de la contourner par un `@unchecked Sendable`.
extension TerminalSession: LocalProcessTerminalViewDelegate {
    nonisolated func sizeChanged(source: LocalProcessTerminalView, newCols: Int, newRows: Int) {}

    nonisolated func setTerminalTitle(source: LocalProcessTerminalView, title: String) {
        MainActor.assumeIsolated { self.reportedTitle = title }
    }

    nonisolated func hostCurrentDirectoryUpdate(source: TerminalView, directory: String?) {
        MainActor.assumeIsolated {
            guard let directory else {
                self.reportedDirectory = nil
                return
            }
            // Un OSC 7 illisible vaut « répertoire inconnu » : mieux qu'un chemin approximatif,
            // dont on se servira comme cible de dépôt de fichiers en J3.
            self.reportedDirectory = OSC7Parser.parse(directory)
        }
    }

    nonisolated func processTerminated(source: TerminalView, exitCode: Int32?) {
        MainActor.assumeIsolated {
            self.state = .exited(code: exitCode)
            AppLogger.terminal.debug("session terminée, code \(exitCode ?? -1, privacy: .public)")
            self.onExit?(exitCode)
        }
    }
}
