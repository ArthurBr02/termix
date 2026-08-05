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

    /// Durée pendant laquelle le maître de multiplexage survit à sa dernière session, en secondes.
    ///
    /// Assez pour qu'une reconnexion immédiate réutilise la connexion existante, assez peu pour
    /// qu'une machine fermée ne garde pas un socket ouvert vers un serveur toute la journée.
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
        // Les options de la fiche passent **avant** celles du multiplexage, et ce n'est pas
        // cosmétique : `ssh` retient la première valeur obtenue pour une option donnée. Un
        // `ControlMaster=no` écrit dans la fiche l'emporte donc sur le nôtre, ce qui donne
        // gratuitement l'interrupteur par hôte prévu comme premier repli si un serveur supporte
        // mal le multiplexage.
        for option in host.extraOptions where !option.isEmpty {
            arguments += ["-o", option]
        }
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

    /// `[utilisateur@]hôte`, ce que `ssh` attend comme destination.
    static func destination(for host: TermixHost) -> String {
        guard let user = host.user, !user.isEmpty else { return host.hostName }
        return "\(user)@\(host.hostName)"
    }

    // MARK: - Canal de contrôle

    /// Options de multiplexage, posées sur **toutes** les sessions.
    ///
    /// En opt-in, personne ne trouverait la case et le canal serait absent partout sans qu'on
    /// sache pourquoi. Contrepartie assumée : une seule connexion TCP partagée par tous les panes
    /// d'un même hôte, qui tombe donc d'un bloc.
    static func multiplexingOptions(controlPath: String) -> [String] {
        [
            "-o", "ControlMaster=auto",
            "-o", "ControlPath=\(controlPath)",
            "-o", "ControlPersist=\(controlPersistSeconds)",
        ]
    }

    /// Prépare de quoi parler au canal de contrôle d'un hôte.
    ///
    /// La destination et le port doivent être **exactement** ceux de la session : `%C` est le
    /// condensé de `%l%h%p%r`, donc le moindre écart désignerait un autre socket, c'est-à-dire
    /// aucun. Le reste de la fiche — clé, rebond, options — n'entre pas dans ce condensé et n'a
    /// rien à faire ici : le canal ne se connecte jamais lui-même.
    static func controlEndpoint(
        for host: TermixHost,
        controlPath: String
    ) throws(BuildError) -> ControlEndpoint {
        try validate(host)

        var options = [
            "-o", "ControlPath=\(controlPath)",
            // Ne jamais devenir maître : le canal se greffe sur la session de l'utilisateur, il
            // n'ouvre pas de connexion pour son propre compte.
            "-o", "ControlMaster=no",
            // Aucune invite possible, ni mot de passe ni empreinte d'hôte à confirmer.
            "-o", "BatchMode=yes",
            // La pièce maîtresse. Sans maître vivant, `ssh` retomberait sur une connexion neuve :
            // 2FA rejouée ou clé FIDO qui clignote pour un simple clic dans l'app. Avec ce
            // ProxyCommand, cette voie échoue immédiatement, sans réseau et sans authentification,
            // et le canal peut répondre honnêtement « indisponible ».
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
