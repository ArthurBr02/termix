import Foundation

/// Construit la ligne de commande `ssh` d'un hôte Termix.
///
/// Type pur, et c'est délibéré : c'est ici que se joue la sûreté de l'invocation. Termix ne passe
/// par aucun shell — `ssh` est exécuté directement — donc il n'y a pas d'injection de commande
/// possible. Le risque réel est ailleurs : une **injection d'argument**, une valeur commençant par
/// `-` que `ssh` prendrait pour une option. Un `hostName` valant `-oProxyCommand=…` suffirait.
/// D'où la validation stricte et le `--` avant la destination.
enum SSHCommandBuilder {
    static let executable = "/usr/bin/ssh"

    /// Au-delà, c'est une boucle de rebonds qu'on n'a pas su détecter autrement.
    static let maximumJumpDepth = 8

    enum BuildError: Error, Equatable, CustomStringConvertible {
        case unknownHost
        case emptyHostName
        case invalidValue(field: String, value: String, reason: String)
        case invalidPort(Int)
        case unknownProxyJump
        case proxyJumpCycle([String])

        var description: String {
            switch self {
            case .unknownHost:
                "ce serveur n'existe plus"
            case .emptyHostName:
                "l'adresse de l'hôte est vide"
            case let .invalidValue(field, value, reason):
                "« \(field) » : \(reason) (« \(value) »)"
            case let .invalidPort(port):
                "port hors bornes : \(port)"
            case .unknownProxyJump:
                "l'hôte de rebond n'existe plus"
            case let .proxyJumpCycle(names):
                "les rebonds tournent en rond : \(names.joined(separator: " → "))"
            }
        }
    }

    /// Survie du maître après sa dernière session : assez pour couvrir une reconnexion immédiate.
    static let controlPersistSeconds = 60

    /// - Parameter host: fiche à joindre.
    /// - Parameter initialDirectory: répertoire où se placer avant de rendre la main au shell.
    ///   Sert à la reconnexion : on retrouve l'endroit où la session avait été coupée.
    /// - Parameter controlPath: `ControlPath` du multiplexage, `%C` non développé. `nil` désactive
    ///   le multiplexage — ce que fait Termix quand le dossier de sockets n'a pas pu être sécurisé.
    /// - Parameter resolve: donne un hôte par identifiant, pour suivre la chaîne de rebonds.
    static func arguments(
        for host: TermixHost,
        initialDirectory: String? = nil,
        controlPath: String? = nil,
        resolve: (UUID) -> TermixHost?
    ) throws(BuildError) -> [String] {
        try validate(host)

        var arguments = ["-tt"]

        if let port = host.port {
            guard (1...65535).contains(port) else { throw .invalidPort(port) }
            arguments += ["-p", String(port)]
        }
        if let identityFile = host.identityFile, !identityFile.isEmpty {
            arguments += ["-i", (identityFile as NSString).expandingTildeInPath]
        }
        if let jump = try jumpSpecification(for: host, resolve: resolve) {
            arguments += ["-J", jump]
        }
        // Avant les nôtres : `ssh` retient la première valeur obtenue, donc un `ControlMaster=no`
        // dans la fiche désactive le multiplexage pour cet hôte.
        for option in host.extraOptions where !option.isEmpty {
            arguments += ["-o", option]
        }
        // Posé explicitement plutôt que laissé au `ssh_config` : le maître de multiplexage fige la
        // valeur qu'il avait à sa naissance et l'impose à toutes les sessions qui s'y grefferont.
        arguments += ["-o", "ForwardAgent=\(host.forwardAgent ? "yes" : "no")"]
        if let controlPath {
            arguments += multiplexingOptions(controlPath: controlPath)
        }

        // `--` ferme l'analyse d'options : même si la validation laissait passer quelque chose, la
        // destination ne pourra pas être relue comme un drapeau.
        arguments += ["--", destination(for: host)]

        if let initialDirectory, !initialDirectory.isEmpty {
            // Passer le `cd` dans la commande distante plutôt que de le taper dans le terminal
            // après coup : c'est atomique, et surtout ça ne risque pas d'atterrir dans une invite
            // de mot de passe si la connexion en demande un.
            try checkNoControlCharacters(field: "répertoire", value: initialDirectory)
            arguments.append(ShellIntegration.resumeCommand(in: initialDirectory))
        }
        return arguments
    }

    /// Vrai si passer de `previous` à `host` demande de tuer le maître de multiplexage en place.
    ///
    /// `%C` ne condense que destination et port : toute autre différence laisse la session se
    /// raccrocher à un maître qui impose encore les options de sa naissance.
    static func requiresFreshControlMaster(
        from previous: TermixHost,
        to host: TermixHost,
        resolve: (UUID) -> TermixHost?
    ) -> Bool {
        guard destination(for: previous) == destination(for: host), previous.port == host.port
        else { return false }
        return (try? arguments(for: previous, resolve: resolve))
            != (try? arguments(for: host, resolve: resolve))
    }

    /// `[utilisateur@]hôte`, ce que `ssh` attend comme destination.
    static func destination(for host: TermixHost) -> String {
        guard let user = host.user, !user.isEmpty else { return host.hostName }
        return "\(user)@\(host.hostName)"
    }

    // MARK: - Canal de contrôle

    /// Posées sur **toutes** les sessions : en opt-in, le canal serait absent partout sans qu'on
    /// sache pourquoi.
    static func multiplexingOptions(controlPath: String) -> [String] {
        [
            "-o", "ControlMaster=auto",
            "-o", "ControlPath=\(controlPath)",
            "-o", "ControlPersist=\(controlPersistSeconds)",
        ]
    }

    /// Destination et port doivent être **exactement** ceux de la session : `%C` condense
    /// `%l%h%p%r`. Le reste de la fiche n'y entre pas, et le canal ne se connecte jamais lui-même.
    static func controlEndpoint(
        for host: TermixHost,
        controlPath: String
    ) throws(BuildError) -> ControlEndpoint {
        try validate(host)

        var options = [
            "-o", "ControlPath=\(controlPath)",
            "-o", "ControlMaster=no",
            "-o", "BatchMode=yes",
            // La pièce maîtresse : sans maître vivant, la connexion de secours de `ssh` échoue ici
            // même, sans réseau ni authentification, au lieu de rejouer une 2FA.
            "-o", "ProxyCommand=/usr/bin/false",
        ]
        if let port = host.port {
            guard (1...65535).contains(port) else { throw .invalidPort(port) }
            options += ["-p", String(port)]
        }

        return ControlEndpoint(
            hostID: host.id,
            displayName: host.name,
            options: options,
            destination: destination(for: host)
        )
    }

    // MARK: - Rebonds

    /// Chaîne de rebonds au format `-J`, séparée par des virgules.
    private static func jumpSpecification(
        for host: TermixHost,
        resolve: (UUID) -> TermixHost?
    ) throws(BuildError) -> String? {
        guard host.proxyJumpID != nil else { return nil }

        var hops: [String] = []
        var visited: Set<UUID> = [host.id]
        var names = [host.name]
        var next = host.proxyJumpID

        while let identifier = next {
            guard let jump = resolve(identifier) else { throw .unknownProxyJump }
            names.append(jump.name)
            guard visited.insert(identifier).inserted else { throw .proxyJumpCycle(names) }
            guard hops.count < maximumJumpDepth else { throw .proxyJumpCycle(names) }

            try validate(jump)
            var hop = destination(for: jump)
            if let port = jump.port {
                guard (1...65535).contains(port) else { throw .invalidPort(port) }
                hop += ":\(port)"
            }
            hops.append(hop)
            next = jump.proxyJumpID
        }

        return hops.isEmpty ? nil : hops.joined(separator: ",")
    }

    // MARK: - Validation

    private static func validate(_ host: TermixHost) throws(BuildError) {
        let hostName = host.hostName.trimmingCharacters(in: .whitespaces)
        guard !hostName.isEmpty else { throw .emptyHostName }

        // Adresse et utilisateur finissent dans la destination, seul endroit où `ssh` pourrait
        // relire une valeur comme un drapeau, et où une espace couperait l'argument en deux.
        try checkDestinationComponent(field: "adresse", value: host.hostName)
        if let user = host.user, !user.isEmpty {
            try checkDestinationComponent(field: "utilisateur", value: user)
        }

        // Clé et options avancées sont passées comme argument de `-i` et `-o` : `getopt` les
        // consomme entières, donc espaces et tirets y sont sans danger — et légitimes. Un
        // `ProxyCommand` ou un chemin de clé à espaces doivent passer.
        if let identityFile = host.identityFile, !identityFile.isEmpty {
            try checkNoControlCharacters(field: "clé", value: identityFile)
        }
        for option in host.extraOptions where !option.isEmpty {
            try checkNoControlCharacters(field: "option", value: option)
        }
    }

    private static func checkDestinationComponent(field: String, value: String) throws(BuildError) {
        try checkNoControlCharacters(field: field, value: value)
        if value.contains(" ") || value.contains("\t") {
            throw .invalidValue(field: field, value: value, reason: "espace interdite")
        }
        // Une valeur commençant par un tiret serait relue par `ssh` comme une option.
        if value.hasPrefix("-") {
            throw .invalidValue(field: field, value: value, reason: "ne peut pas commencer par « - »")
        }
    }

    /// Un saut de ligne ou un NUL fabriquerait un argument que `ssh` ne verrait pas comme prévu.
    private static func checkNoControlCharacters(field: String, value: String) throws(BuildError) {
        if value.unicodeScalars.contains(where: { CharacterSet.controlCharacters.contains($0) }) {
            throw .invalidValue(field: field, value: value, reason: "caractère de contrôle interdit")
        }
    }
}
