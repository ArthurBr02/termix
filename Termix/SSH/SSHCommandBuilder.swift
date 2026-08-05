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

    /// - Parameter host: fiche à joindre.
    /// - Parameter initialDirectory: répertoire où se placer avant de rendre la main au shell.
    ///   Sert à la reconnexion : on retrouve l'endroit où la session avait été coupée.
    /// - Parameter resolve: donne un hôte par identifiant, pour suivre la chaîne de rebonds.
    static func arguments(
        for host: TermixHost,
        initialDirectory: String? = nil,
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
        for option in host.extraOptions where !option.isEmpty {
            arguments += ["-o", option]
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

    /// `[utilisateur@]hôte`, ce que `ssh` attend comme destination.
    static func destination(for host: TermixHost) -> String {
        guard let user = host.user, !user.isEmpty else { return host.hostName }
        return "\(user)@\(host.hostName)"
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
