import Foundation

/// Ce que la machine distante sait faire, sondé en un seul aller-retour.
struct CronCapabilities: Equatable, Sendable {
    var hasCron: Bool
    var hasSystemd: Bool
    /// Ticket `sudo -n` valide au moment de la sonde. Termix ne manipule jamais de mot de passe :
    /// sans ticket, tout le root-only passe en lecture seule, visible et verrouillé.
    var canSudo: Bool
    var user: String
    /// Décalage brut, `+0200`.
    var utcOffset: String
    /// Abréviation locale, `CEST`.
    var timeZoneAbbreviation: String
    /// Identifiant Olson quand la machine le donne — `Europe/Paris`.
    var timeZoneIdentifier: String?

    /// Fuseau à utiliser pour calculer les prochaines exécutions.
    ///
    /// L'identifiant est préféré au décalage : lui seul connaît les changements d'heure à venir.
    var timeZone: TimeZone {
        if let timeZoneIdentifier, let zone = TimeZone(identifier: timeZoneIdentifier) {
            return zone
        }
        if let seconds = Self.seconds(fromOffset: utcOffset), let zone = TimeZone(secondsFromGMT: seconds) {
            return zone
        }
        return .gmt
    }

    /// Fuseau en toutes lettres. « Prochaine exécution 03:15 » sans ça est un mensonge sur une
    /// machine en UTC.
    var timeZoneLabel: String {
        let offset = utcOffset.isEmpty ? "" : "UTC\(utcOffset.prefix(3)):\(utcOffset.suffix(2))"
        return [timeZoneIdentifier, timeZoneAbbreviation, offset]
            .compactMap { $0?.isEmpty == false ? $0 : nil }
            .joined(separator: " · ")
    }

    private static func seconds(fromOffset text: String) -> Int? {
        guard text.count == 5, let sign = text.first,
              let hours = Int(text.dropFirst().prefix(2)),
              let minutes = Int(text.suffix(2))
        else { return nil }
        let magnitude = hours * 3600 + minutes * 60
        return sign == "-" ? -magnitude : magnitude
    }
}

/// Une source de tâches planifiées sur la machine.
enum CronBranch: Equatable, Hashable, Sendable, Identifiable {
    case userCrontab
    case rootCrontab
    case systemCrontab
    case cronD(path: String)

    var id: String {
        switch self {
        case .userCrontab: "user"
        case .rootCrontab: "root"
        case .systemCrontab: "/etc/crontab"
        case let .cronD(path): path
        }
    }

    var title: String {
        switch self {
        case .userCrontab: "Ma crontab"
        case .rootCrontab: "Crontab de root"
        case .systemCrontab: "/etc/crontab"
        case let .cronD(path): (path as NSString).lastPathComponent
        }
    }

    /// Une crontab utilisateur n'a pas de champ *utilisateur*, les fichiers système si.
    var dialect: CrontabDocument.Dialect {
        switch self {
        case .userCrontab, .rootCrontab: .user
        case .systemCrontab, .cronD: .system
        }
    }

    var requiresRoot: Bool {
        switch self {
        case .userCrontab: false
        case .rootCrontab, .systemCrontab, .cronD: true
        }
    }

    /// cron ignore **silencieusement** les fichiers de `/etc/cron.d` dont le nom contient autre
    /// chose que des lettres, chiffres, tirets et soulignés — un `.dpkg-dist` typiquement.
    var isIgnoredByCron: Bool {
        guard case let .cronD(path) = self else { return false }
        let name = (path as NSString).lastPathComponent
        return !name.allSatisfy { $0.isLetter || $0.isNumber || $0 == "-" || $0 == "_" }
    }
}

/// Un timer systemd, tel que `systemctl` le rapporte.
struct SystemdTimer: Equatable, Sendable, Identifiable {
    var unit: String
    /// Prochaine échéance, texte de `systemctl` repris tel quel — lui seul connaît son calendrier.
    var next: String
    var activates: String
    var isEnabled: Bool?

    var id: String { unit }
}

enum CronServiceError: Error, Equatable, CustomStringConvertible {
    case channel(String)
    case needsRoot
    case modifiedSinceRead
    case commandFailed(String)

    var description: String {
        switch self {
        case let .channel(reason): reason
        case .needsRoot:
            "Cette écriture demande root, et aucun ticket sudo n'est valide sur cet hôte."
        case .modifiedSinceRead:
            """
            Le fichier a changé sur la machine depuis sa lecture. Rien n'a été écrit : \
            rechargez-le avant de le modifier.
            """
        case let .commandFailed(message): message
        }
    }
}

/// Lecture et écriture des tâches planifiées d'un hôte, par le canal de contrôle.
///
/// Aucune connexion neuve : sans session ouverte vers l'hôte, le canal répond `unavailable` et le
/// service le dit. Une fenêtre de tâches planifiées ne doit pas pouvoir rejouer une 2FA.
actor CronService {
    private let channel: ControlChannel
    private var cachedCapabilities: CronCapabilities?

    init(channel: ControlChannel) {
        self.channel = channel
    }

    // MARK: - Sonde

    /// Présence de cron, de systemd, ticket sudo et fuseau distant : une commande, un aller-retour.
    func capabilities(refresh: Bool = false) async throws(CronServiceError) -> CronCapabilities {
        if !refresh, let cachedCapabilities { return cachedCapabilities }

        let command = """
        printf 'cron=%s\\n' "$(command -v crontab >/dev/null 2>&1 && echo 1 || echo 0)"; \
        printf 'systemd=%s\\n' "$(command -v systemctl >/dev/null 2>&1 && echo 1 || echo 0)"; \
        printf 'sudo=%s\\n' "$(sudo -n true >/dev/null 2>&1 && echo 1 || echo 0)"; \
        printf 'user=%s\\n' "$(id -un)"; \
        printf 'offset=%s\\n' "$(date +%z)"; \
        printf 'abbrev=%s\\n' "$(date +%Z)"; \
        printf 'zone=%s\\n' "$(cat /etc/timezone 2>/dev/null || \
        readlink -f /etc/localtime 2>/dev/null | sed 's|.*/zoneinfo/||')"
        """

        let output = try await run(command)
        var values: [String: String] = [:]
        for line in output.split(separator: "\n") {
            guard let equals = line.firstIndex(of: "=") else { continue }
            values[String(line[line.startIndex..<equals])] =
                String(line[line.index(after: equals)...]).trimmingCharacters(in: .whitespaces)
        }

        let zone = values["zone"] ?? ""
        let capabilities = CronCapabilities(
            hasCron: values["cron"] == "1",
            hasSystemd: values["systemd"] == "1",
            canSudo: values["sudo"] == "1",
            user: values["user"] ?? "",
            utcOffset: values["offset"] ?? "",
            timeZoneAbbreviation: values["abbrev"] ?? "",
            timeZoneIdentifier: zone.isEmpty ? nil : zone
        )
        cachedCapabilities = capabilities
        return capabilities
    }

    // MARK: - Lecture

    /// Branches lisibles sur cet hôte, dans l'ordre d'affichage.
    ///
    /// Les branches root apparaissent même sans ticket sudo : elles seront verrouillées, avec le
    /// motif affiché. « Qu'est-ce qui tourne à 3 h du matin sur cette machine ? » est souvent la
    /// vraie question, et masquer la réponse serait pire que la montrer en lecture seule.
    func branches() async throws(CronServiceError) -> [CronBranch] {
        let capabilities = try await capabilities()
        guard capabilities.hasCron else { return [] }

        var found: [CronBranch] = [.userCrontab, .rootCrontab, .systemCrontab]
        let listing = try await run("ls -1 /etc/cron.d 2>/dev/null || true")
        for name in listing.split(separator: "\n") {
            let trimmed = name.trimmingCharacters(in: .whitespaces)
            guard !trimmed.isEmpty else { continue }
            found.append(.cronD(path: "/etc/cron.d/\(trimmed)"))
        }
        return found
    }

    func read(_ branch: CronBranch) async throws(CronServiceError) -> CrontabDocument {
        let command = switch branch {
        // `|| true` : `crontab -l` sort en erreur quand il n'y a pas de crontab, ce qui est un
        // état parfaitement normal et non une panne.
        case .userCrontab:
            "crontab -l 2>/dev/null || true"
        case .rootCrontab:
            "sudo -n crontab -u root -l 2>/dev/null || true"
        case .systemCrontab:
            "cat -- /etc/crontab 2>/dev/null || true"
        case let .cronD(path):
            "cat -- \(ShellIntegration.singleQuoted(path)) 2>/dev/null || true"
        }
        let output = try await runRaw(command)
        return CrontabDocument.parse(output, dialect: branch.dialect)
    }

    // MARK: - Écriture

    /// Écrit une branche, après avoir vérifié que la machine a toujours ce qu'on croit avoir lu.
    ///
    /// La relecture n'est pas un confort : un patch calculé sur des décalages périmés n'écrase pas
    /// la version de l'autre, il insère des octets au milieu d'une autre ligne et produit un
    /// fichier que personne n'a écrit — que cron lira dans la minute.
    func write(
        _ branch: CronBranch, data: Data, expecting hash: String
    ) async throws(CronServiceError) {
        let capabilities = try await capabilities()
        if branch.requiresRoot, !capabilities.canSudo { throw .needsRoot }

        let current = try await read(branch)
        guard current.sha256 == hash else { throw .modifiedSinceRead }

        switch branch {
        case .userCrontab:
            // `crontab -` valide le contenu et recharge le démon : c'est la seule voie propre.
            try await run("crontab -", input: data)
        case .rootCrontab:
            try await run("sudo -n crontab -u root -", input: data)
        case .systemCrontab:
            try await writeFile(at: "/etc/crontab", data: data, privileged: true)
        case let .cronD(path):
            try await writeFile(at: path, data: data, privileged: true)
        }
    }

    private func writeFile(
        at path: String, data: Data, privileged: Bool
    ) async throws(CronServiceError) {
        let command = ShellIntegration.atomicWriteCommand(to: path)
        let wrapped = privileged
            ? "sudo -n sh -c \(ShellIntegration.singleQuoted(command))"
            : command
        try await run(wrapped, input: data)
    }

    // MARK: - Timers systemd

    /// Les timers **système**. Ceux de `systemctl --user` sont hors périmètre : depuis une session
    /// non interactive, sans `XDG_RUNTIME_DIR` ni *lingering*, on afficherait « aucun timer » à
    /// quelqu'un qui en a — un mensonge silencieux. L'interface le dit explicitement.
    func timers() async throws(CronServiceError) -> [SystemdTimer] {
        let capabilities = try await capabilities()
        guard capabilities.hasSystemd else { return [] }

        let output = try await run("""
        echo '#timers'; systemctl list-timers --all --no-pager --no-legend 2>/dev/null; \
        echo '#files'; systemctl list-unit-files --type=timer --no-pager --no-legend 2>/dev/null
        """)

        var timers: [SystemdTimer] = []
        var states: [String: Bool] = [:]
        var section = ""

        for rawLine in output.split(separator: "\n") {
            let line = rawLine.trimmingCharacters(in: .whitespaces)
            if line.hasPrefix("#") {
                section = line
                continue
            }
            guard !line.isEmpty else { continue }

            if section == "#timers" {
                // Les colonnes de dates contiennent des espaces : c'est le nom d'unité, seul jeton
                // en `.timer`, qui sert de repère plutôt qu'un découpage par position.
                let tokens = line.split(whereSeparator: \.isWhitespace).map(String.init)
                guard let index = tokens.firstIndex(where: { $0.hasSuffix(".timer") }) else {
                    continue
                }
                timers.append(SystemdTimer(
                    unit: tokens[index],
                    next: tokens[..<index].joined(separator: " "),
                    activates: tokens[(index + 1)...].joined(separator: " "),
                    isEnabled: nil
                ))
            } else if section == "#files" {
                let tokens = line.split(whereSeparator: \.isWhitespace).map(String.init)
                guard tokens.count >= 2 else { continue }
                states[tokens[0]] = tokens[1] == "enabled"
            }
        }

        return timers.map { timer in
            var resolved = timer
            resolved.isEnabled = states[timer.unit]
            return resolved
        }
    }

    /// Les seules écritures systemd autorisées. Écrire une unité, ce serait deux fichiers root, un
    /// `daemon-reload` sur PID 1, et une unité mal formée peut casser le démarrage — c'est une
    /// fonctionnalité à part entière, pas un complément.
    enum TimerAction: String, Sendable, CaseIterable {
        case start
        case stop
        case enable
        case disable

        var label: String {
            switch self {
            case .start: "Démarrer"
            case .stop: "Arrêter"
            case .enable: "Activer au démarrage"
            case .disable: "Désactiver au démarrage"
            }
        }
    }

    func perform(_ action: TimerAction, on unit: String) async throws(CronServiceError) {
        let capabilities = try await capabilities()
        guard capabilities.canSudo else { throw .needsRoot }
        try await run("sudo -n systemctl \(action.rawValue) \(ShellIntegration.singleQuoted(unit))")
    }

    /// Contenu de l'unité, tel que `systemctl cat` le rend.
    func unitDefinition(of unit: String) async throws(CronServiceError) -> String {
        try await run("systemctl cat \(ShellIntegration.singleQuoted(unit)) 2>&1 || true")
    }

    // MARK: - Exécution

    @discardableResult
    private func run(_ command: String, input: Data? = nil) async throws(CronServiceError) -> String {
        String(decoding: try await runRaw(command, input: input), as: UTF8.self)
    }

    private func runRaw(
        _ command: String, input: Data? = nil
    ) async throws(CronServiceError) -> Data {
        do {
            return try await channel.run(command, input: input).standardOutput
        } catch {
            switch error {
            case .unavailable, .timedOut, .launchFailed:
                throw .channel(String(describing: error))
            case let .commandFailed(_, message):
                throw .commandFailed(message.isEmpty ? String(describing: error) : message)
            }
        }
    }
}
