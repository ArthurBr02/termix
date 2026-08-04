import AppKit
import Foundation
import SwiftTerm

/// Une session de shell local : un PTY, son émulateur, et ce qu'on en sait.
///
/// La `NSView` est détenue par la session, pas par la vue SwiftUI : SwiftUI reconstruit ses vues à
/// la moindre mutation d'état, et recréer le terminal tuerait le shell à chaque affichage.
@MainActor
@Observable
final class LocalSession: Identifiable {
    enum State: Equatable, Sendable {
        case idle
        case running
        /// Le processus s'est terminé. `code` est nil quand l'erreur vient des entrées/sorties.
        case exited(code: Int32?)
    }

    let id = UUID()

    @ObservationIgnored
    let view = TermixTerminalView(frame: .zero)

    /// Titre annoncé par le shell (OSC 0/2), à défaut le nom du répertoire courant.
    private(set) var reportedTitle: String?
    /// Répertoire annoncé par un OSC 7. Nil tant qu'aucune intégration shell ne l'émet.
    private(set) var reportedDirectory: HostDirectory?
    /// Répertoire du shell lu dans le noyau — toujours disponible pour une session locale.
    private(set) var workingDirectory: String?
    private(set) var state: State = .idle

    /// Invoqué quand l'utilisateur clique dans le terminal, pour que la fenêtre déplace son focus.
    @ObservationIgnored
    var onActivate: (() -> Void)?

    /// Ce qu'affiche l'en-tête du pane : le répertoire courant, plus parlant dans une grille que le
    /// titre `user@machine` que posent la plupart des shells.
    var displayTitle: String {
        if let path = workingDirectory ?? reportedDirectory?.path { return Self.abbreviate(path) }
        if let reportedTitle, !reportedTitle.isEmpty { return reportedTitle }
        return "shell"
    }

    /// Chemin complet, pour l'infobulle de l'en-tête.
    var displayPath: String? { workingDirectory ?? reportedDirectory?.path }

    init() {
        view.processDelegate = self
        view.onMouseDown = { [weak self] in self?.onActivate?() }
    }

    /// Lance `$SHELL` en shell de connexion. Sans effet si la session tourne déjà.
    ///
    /// - Parameter directory: répertoire de départ ; le dossier personnel par défaut, car une app
    ///   lancée depuis le Finder hérite de `/` comme répertoire courant.
    func start(in directory: String? = nil) {
        guard state == .idle else { return }
        state = .running

        let shell = Self.loginShell()
        // Le tiret devant argv[0] est ce qui fait un shell de connexion : sans lui, ni `.zprofile`
        // ni le PATH construit par `path_helper` ne sont chargés quand l'app est lancée depuis le
        // Finder, et l'utilisateur perd la moitié de ses commandes.
        let execName = "-" + (shell as NSString).lastPathComponent

        view.startProcess(
            executable: shell,
            args: [],
            environment: Self.environment(),
            execName: execName,
            currentDirectory: directory ?? FileManager.default.homeDirectoryForCurrentUser.path
        )
    }

    func terminate() {
        guard state == .running else { return }
        view.terminate()
    }

    /// Relit le répertoire du shell dans le noyau.
    ///
    /// Appelé à intervalle régulier par la fenêtre : `cd` ne produit aucun signal observable, et
    /// interroger le noyau coûte un appel système par pane.
    func refreshWorkingDirectory() {
        guard state == .running else { return }
        let path = ProcessDirectory.current(of: view.process.shellPid)
        if path != workingDirectory { workingDirectory = path }
    }

    /// Donne le focus clavier au terminal.
    func focus() {
        guard let window = view.window else { return }
        window.makeFirstResponder(view)
    }

    func showFindBar() {
        view.showFindBar()
    }

    /// Envoie du texte au shell, terminé par un retour chariot.
    func send(line: String) {
        view.send(txt: line + "\r")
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
extension LocalSession: LocalProcessTerminalViewDelegate {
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
            // dont on se servira plus tard comme cible de dépôt de fichiers.
            self.reportedDirectory = OSC7Parser.parse(directory)
        }
    }

    nonisolated func processTerminated(source: TerminalView, exitCode: Int32?) {
        MainActor.assumeIsolated {
            self.state = .exited(code: exitCode)
            AppLogger.terminal.debug("session terminée, code \(exitCode ?? -1, privacy: .public)")
        }
    }
}
