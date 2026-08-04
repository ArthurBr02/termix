import Foundation

/// Un hôte que Termix gère lui-même, c'est-à-dire qu'il écrit dans `~/.ssh/config.d/termix.conf`.
///
/// Ce type n'est jamais sérialisé en JSON : le fichier `ssh_config` **est** son stockage. Le relire
/// avec `SSHConfigParser` est la seule façon d'éviter que les deux divergent — et l'utilisateur
/// reste libre d'éditer le fichier à la main.
struct ManagedHost: Equatable, Sendable, Identifiable {
    var alias: String
    var hostName: String?
    var user: String?
    var port: Int?
    var identityFiles: [String] = []
    var proxyJump: String?
    /// Options que Termix n'expose pas dans son éditeur mais qu'il ne doit pas perdre en
    /// réécrivant le fichier.
    var extraOptions: [ManagedOption] = []

    var id: String { alias }

    init(
        alias: String,
        hostName: String? = nil,
        user: String? = nil,
        port: Int? = nil,
        identityFiles: [String] = [],
        proxyJump: String? = nil,
        extraOptions: [ManagedOption] = []
    ) {
        self.alias = alias
        self.hostName = hostName
        self.user = user
        self.port = port
        self.identityFiles = identityFiles
        self.proxyJump = proxyJump
        self.extraOptions = extraOptions
    }
}

/// Une option libre `mot-clé arguments`.
struct ManagedOption: Equatable, Sendable {
    var keyword: String
    var arguments: [String]
}

enum SSHConfigRenderError: Error, Equatable, CustomStringConvertible {
    case emptyAlias
    case invalidAlias(String, character: String)
    case duplicateAlias(String)
    case invalidValue(keyword: String, value: String)
    case reservedKeyword(String)

    var description: String {
        switch self {
        case .emptyAlias:
            "l'alias ne peut pas être vide"
        case let .invalidAlias(alias, character):
            "l'alias « \(alias) » contient un caractère interdit (\(character))"
        case let .duplicateAlias(alias):
            "l'alias « \(alias) » est déclaré deux fois"
        case let .invalidValue(keyword, value):
            "la valeur de « \(keyword) » contient un caractère interdit : « \(value) »"
        case let .reservedKeyword(keyword):
            "« \(keyword) » ne peut pas être écrit par Termix"
        }
    }
}

/// Fabrique le contenu de `termix.conf` à partir des hôtes gérés.
///
/// Séparé de l'écriture sur disque : c'est la partie où une erreur coûte cher, et elle doit pouvoir
/// être éprouvée sans toucher au moindre fichier.
enum SSHConfigRenderer {
    static let managedFileName = "termix.conf"

    /// Mots-clés que Termix refuse d'écrire.
    ///
    /// `Include` ouvrirait une porte vers n'importe quel fichier depuis un champ de l'interface ;
    /// `Host` et `Match` casseraient la structure du fichier généré.
    static let reservedKeywords: Set<String> = ["include", "host", "match"]

    static func render(_ hosts: [ManagedHost], generatedAt: Date = Date()) throws(SSHConfigRenderError) -> String {
        try validate(hosts)

        var lines: [String] = [
            "# Fichier géré par Termix — ne pas modifier à la main.",
            "# Termix le réécrit entièrement à chaque enregistrement d'hôte.",
            "# Vos réglages personnels vont dans ~/.ssh/config, jamais ici.",
            "# Dernière écriture : \(Self.timestamp(generatedAt)).",
        ]

        for host in hosts {
            lines.append("")
            lines.append("Host \(host.alias)")
            appendOption(&lines, "HostName", host.hostName)
            appendOption(&lines, "User", host.user)
            appendOption(&lines, "Port", host.port.map(String.init))
            for identityFile in host.identityFiles {
                appendOption(&lines, "IdentityFile", identityFile)
            }
            appendOption(&lines, "ProxyJump", host.proxyJump)
            for option in host.extraOptions {
                lines.append("    \(option.keyword) \(option.arguments.map(quoteIfNeeded).joined(separator: " "))")
            }
        }

        // Sans ce bloc final, tout ce que l'utilisateur écrit après la ligne `Include` dans son
        // `~/.ssh/config` — ses réglages globaux, typiquement — serait rattaché au dernier `Host`
        // ci-dessus. OpenSSH déplie l'inclusion sur place et laisse le bloc courant ouvert
        // (vérifié en test, `includeLeaksCurrentBlock`). Un `Host *` sans option rétablit un
        // contexte qui s'applique à tous les hôtes, donc équivalent à un préambule.
        lines.append("")
        lines.append("# Rétablit un contexte global pour les lignes qui suivent l'Include dans")
        lines.append("# ~/.ssh/config : sans lui, elles seraient rattachées au dernier Host ci-dessus.")
        lines.append("Host *")
        lines.append("")

        return lines.joined(separator: "\n")
    }

    /// Relit un `termix.conf` pour retrouver les hôtes gérés.
    static func hosts(from config: SSHConfig) -> [ManagedHost] {
        var result: [ManagedHost] = []
        for section in config.sections {
            guard case let .host(patterns) = section.kind,
                  patterns.count == 1,
                  let pattern = patterns.first,
                  !pattern.hasWildcard,
                  !pattern.isNegated
            else { continue }

            var host = ManagedHost(alias: pattern.text)
            for option in section.options {
                switch option.key {
                case "hostname": host.hostName = option.arguments.first
                case "user": host.user = option.arguments.first
                case "port": host.port = option.arguments.first.flatMap(Int.init)
                case "identityfile": host.identityFiles += option.arguments
                case "proxyjump": host.proxyJump = option.arguments.first
                default:
                    host.extraOptions.append(
                        ManagedOption(keyword: option.keyword, arguments: option.arguments)
                    )
                }
            }
            result.append(host)
        }
        return result
    }

    // MARK: - Validation

    private static func validate(_ hosts: [ManagedHost]) throws(SSHConfigRenderError) {
        var seen = Set<String>()
        for host in hosts {
            guard !host.alias.isEmpty else { throw .emptyAlias }
            // Un alias à joker ne serait pas connectable, et espaces, guillemets, `#` ou saut de
            // ligne permettraient d'injecter des directives arbitraires depuis un champ de saisie.
            for character in host.alias where " \t\n\r\"'#=*?!,".contains(character) {
                throw .invalidAlias(host.alias, character: String(character))
            }
            guard seen.insert(host.alias.lowercased()).inserted else {
                throw .duplicateAlias(host.alias)
            }

            try check("HostName", host.hostName)
            try check("User", host.user)
            try check("ProxyJump", host.proxyJump)
            for identityFile in host.identityFiles { try check("IdentityFile", identityFile) }
            for option in host.extraOptions {
                guard !Self.reservedKeywords.contains(option.keyword.lowercased()) else {
                    throw .reservedKeyword(option.keyword)
                }
                try check(option.keyword, option.keyword)
                for argument in option.arguments { try check(option.keyword, argument) }
            }
        }
    }

    /// Le vrai danger est le saut de ligne : il transformerait une valeur en directive.
    private static func check(_ keyword: String, _ value: String?) throws(SSHConfigRenderError) {
        guard let value else { return }
        guard !value.contains("\n"), !value.contains("\r"), !value.contains("\0") else {
            throw .invalidValue(keyword: keyword, value: value)
        }
    }

    // MARK: - Mise en forme

    private static func appendOption(_ lines: inout [String], _ keyword: String, _ value: String?) {
        guard let value, !value.isEmpty else { return }
        lines.append("    \(keyword) \(quoteIfNeeded(value))")
    }

    private static func quoteIfNeeded(_ value: String) -> String {
        let needsQuotes = value.contains(" ") || value.contains("\t") || value.contains("#")
            || value.isEmpty
        return needsQuotes ? "\"\(value)\"" : value
    }

    private static func timestamp(_ date: Date) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.timeZone = TimeZone.current
        formatter.dateFormat = "yyyy-MM-dd HH:mm:ss"
        return formatter.string(from: date)
    }
}
