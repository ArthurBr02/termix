import Foundation

/// Ce qu'il faut pour parler au canal de contrôle d'un hôte, figé à la construction.
///
/// Comme `SSHTarget`, l'endpoint ne garde pas de référence vers le magasin : modifier une fiche ne
/// doit pas changer sous les pieds d'un canal déjà ouvert.
struct ControlEndpoint: Equatable, Hashable, Sendable {
    var hostID: UUID
    var displayName: String
    /// Options de connexion, `%C` non développé — c'est `ssh` qui s'en charge.
    var options: [String]
    /// `[utilisateur@]hôte`, à l'identique de la session, sans quoi `%C` désignerait un autre socket.
    var destination: String

    /// Arguments d'une commande jouée sur l'hôte.
    ///
    /// `-T` : pas de pseudo-terminal. Une commande de service n'a rien à faire dans un tty, et sans
    /// tty le shell distant est non interactif — donc pas d'historique, pas de `.bashrc`, rien qui
    /// laisse une trace de ce que Termix a demandé de son propre chef.
    func arguments(running command: String) -> [String] {
        options + ["-T", "--", destination, command]
    }

    /// Arguments d'un verbe de multiplexage : `check`, `exit`…
    func arguments(verb: String) -> [String] {
        options + ["-O", verb, "--", destination]
    }
}

/// Seconde connexion `ssh`, greffée sur le socket de multiplexage de la session de l'utilisateur.
///
/// C'est par là que Termix fait ses commandes de service — sonder les capacités d'un hôte, lire une
/// crontab, écrire un fichier — sans jamais toucher au terminal de l'utilisateur. Les trois autres
/// voies possibles ont été écartées au cadrage : injecter des commandes dans le PTY (course avec la
/// frappe, pollution du scrollback et de l'historique, sortie illisible dès qu'un prompt est
/// coloré), passer par SFTP (qui ne donne pas `crontab -l`), ou ouvrir une connexion neuve.
///
/// **Sans maître vivant, le canal répond `unavailable` et rien d'autre.** Ouvrir une connexion de
/// secours rejouerait la 2FA ou ferait clignoter une clé FIDO sur un simple clic dans l'app ; c'est
/// exactement ce que le `ProxyCommand=/usr/bin/false` de l'endpoint rend impossible.
actor ControlChannel {
    struct Output: Sendable {
        var status: Int32
        var standardOutput: Data

        var text: String { String(decoding: standardOutput, as: UTF8.self) }
    }

    enum ChannelError: Error, Equatable, CustomStringConvertible {
        /// Aucun maître de multiplexage : pas de session ouverte vers cet hôte, ou elle est tombée.
        case unavailable
        case launchFailed(String)
        case timedOut
        case commandFailed(status: Int32, message: String)

        var description: String {
            switch self {
            case .unavailable:
                "aucune session ouverte vers cet hôte : le canal de contrôle a besoin d'une "
                    + "connexion existante"
            case let .launchFailed(reason):
                "ssh n'a pas pu être lancé : \(reason)"
            case .timedOut:
                "l'hôte n'a pas répondu à temps"
            case let .commandFailed(status, message):
                message.isEmpty ? "la commande a échoué (code \(status))" : message
            }
        }
    }

    /// De quoi couvrir une commande distante ordinaire sans laisser l'interface figée si l'hôte
    /// part en vrille.
    static let defaultTimeout = Duration.seconds(20)
    /// Un `-O check` ne fait que dialoguer avec un socket local : s'il traîne, c'est qu'il est mort.
    static let probeTimeout = Duration.seconds(5)

    let endpoint: ControlEndpoint

    init(endpoint: ControlEndpoint) {
        self.endpoint = endpoint
    }

    /// Y a-t-il un maître vivant pour cet hôte ?
    ///
    /// Ne dit rien de la joignabilité du serveur : `ssh` interroge son propre multiplexeur, qui
    /// vérifie que la connexion tient encore.
    func probe() async -> Bool {
        let output = try? await ProcessRunner.run(
            executable: SSHCommandBuilder.executable,
            arguments: endpoint.arguments(verb: "check"),
            timeout: Self.probeTimeout
        )
        return output?.isSuccess ?? false
    }

    /// Joue une commande sur l'hôte et rend sa sortie.
    ///
    /// - Parameter input: alimente l'entrée standard de la commande distante.
    @discardableResult
    func run(
        _ command: String,
        input: Data? = nil,
        timeout: Duration = ControlChannel.defaultTimeout
    ) async throws(ChannelError) -> Output {
        let output: ProcessRunner.Output
        do {
            output = try await ProcessRunner.run(
                executable: SSHCommandBuilder.executable,
                arguments: endpoint.arguments(running: command),
                input: input,
                timeout: timeout
            )
        } catch {
            switch error {
            case .timedOut: throw .timedOut
            case let .launchFailed(reason): throw .launchFailed(reason)
            case .scratchFileUnavailable: throw .launchFailed(String(describing: error))
            }
        }

        if output.isSuccess {
            return Output(status: output.status, standardOutput: output.standardOutput)
        }

        // 255 est le code de `ssh` lui-même, pas celui de la commande distante : soit le maître a
        // disparu, soit le transport a lâché en route. On tranche en réinterrogeant le
        // multiplexeur plutôt qu'en lisant `stderr`, qui n'est pas une interface.
        if output.status == 255, await !probe() {
            AppLogger.ssh.debug("canal de contrôle indisponible pour un hôte")
            throw .unavailable
        }
        throw .commandFailed(status: output.status, message: output.errorText)
    }

    /// Écrit un fichier sur l'hôte, contenu passé par l'entrée standard.
    ///
    /// Jamais de contenu sur la ligne de commande : il finirait dans les journaux du serveur et
    /// dans la table des processus, visible de tout le monde.
    func write(
        _ data: Data,
        to path: String,
        timeout: Duration = ControlChannel.defaultTimeout
    ) async throws(ChannelError) {
        try await run(ShellIntegration.atomicWriteCommand(to: path), input: data, timeout: timeout)
    }

    /// Ferme le maître de multiplexage, et avec lui toutes les sessions qui s'y greffent.
    ///
    /// Sert au nettoyage et au diagnostic ; ce n'est pas une opération ordinaire.
    func disconnect() async {
        _ = try? await ProcessRunner.run(
            executable: SSHCommandBuilder.executable,
            arguments: endpoint.arguments(verb: "exit"),
            timeout: Self.probeTimeout
        )
    }
}
