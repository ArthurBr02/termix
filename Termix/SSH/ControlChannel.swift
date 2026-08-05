import Foundation

/// Ce qu'il faut pour parler au canal de contrôle d'un hôte, figé à la construction — comme
/// `SSHTarget`, pour qu'une fiche modifiée ne change pas sous les pieds d'un canal ouvert.
struct ControlEndpoint: Equatable, Hashable, Sendable {
    var hostID: UUID
    var displayName: String
    var options: [String]
    /// À l'identique de la session, sans quoi `%C` désignerait un autre socket.
    var destination: String

    /// `-T` : sans tty, le shell distant est non interactif, donc sans historique ni `.bashrc`.
    func arguments(running command: String) -> [String] {
        options + ["-T", "--", destination, command]
    }

    func arguments(verb: String) -> [String] {
        options + ["-O", verb, "--", destination]
    }

    /// `ssh -s hôte sftp` : le sous-système parle son protocole binaire sur l'entrée et la sortie
    /// standard, par la connexion déjà ouverte.
    func arguments(subsystem: String) -> [String] {
        options + ["-s", "--", destination, subsystem]
    }
}

/// Seconde connexion `ssh`, greffée sur le socket de multiplexage de la session de l'utilisateur :
/// les commandes de service passent par là plutôt que par le terminal.
///
/// Sans maître vivant, le canal répond `unavailable` et rien d'autre — une connexion de secours
/// rejouerait la 2FA ou ferait clignoter une clé FIDO sur un simple clic.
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

    static let defaultTimeout = Duration.seconds(20)
    /// Un `-O check` ne parle qu'à un socket local : s'il traîne, c'est qu'il est mort.
    static let probeTimeout = Duration.seconds(5)

    let endpoint: ControlEndpoint

    init(endpoint: ControlEndpoint) {
        self.endpoint = endpoint
    }

    /// Y a-t-il un maître vivant pour cet hôte ?
    func probe() async -> Bool {
        let output = try? await ProcessRunner.run(
            executable: SSHCommandBuilder.executable,
            arguments: endpoint.arguments(verb: "check"),
            timeout: Self.probeTimeout
        )
        return output?.isSuccess ?? false
    }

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

        // 255 est le code de `ssh` lui-même, pas celui de la commande : maître disparu ou
        // transport tombé. On tranche en réinterrogeant le multiplexeur, pas en lisant stderr.
        if output.status == 255, await !probe() {
            AppLogger.ssh.debug("canal de contrôle indisponible pour un hôte")
            throw .unavailable
        }
        throw .commandFailed(status: output.status, message: output.errorText)
    }

    /// Contenu par l'entrée standard : sur la ligne de commande, il serait visible de tous dans la
    /// table des processus du serveur.
    func write(
        _ data: Data,
        to path: String,
        timeout: Duration = ControlChannel.defaultTimeout
    ) async throws(ChannelError) {
        try await run(ShellIntegration.atomicWriteCommand(to: path), input: data, timeout: timeout)
    }

    /// Ferme le maître, et avec lui toutes les sessions qui s'y greffent.
    func disconnect() async {
        _ = try? await ProcessRunner.run(
            executable: SSHCommandBuilder.executable,
            arguments: endpoint.arguments(verb: "exit"),
            timeout: Self.probeTimeout
        )
    }
}
