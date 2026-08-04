import Foundation

/// D'où vient une déclaration : fichier et numéro de ligne.
///
/// Indispensable pour l'éditeur d'hôtes : Termix n'écrit que dans son propre fichier, il doit donc
/// pouvoir dire à l'utilisateur « cette option vient de `~/.ssh/config:42`, je ne la toucherai pas ».
struct SSHConfigOrigin: Equatable, Hashable, Sendable, CustomStringConvertible {
    var path: String
    var line: Int

    var description: String { "\(path):\(line)" }
}

/// Motif d'hôte façon OpenSSH : `*`, `?`, et négation par `!`.
struct SSHPattern: Equatable, Hashable, Sendable {
    /// Motif sans son `!` éventuel.
    var text: String
    var isNegated: Bool

    init(_ raw: String) {
        isNegated = raw.hasPrefix("!")
        text = isNegated ? String(raw.dropFirst()) : raw
    }

    var hasWildcard: Bool { text.contains("*") || text.contains("?") }

    /// OpenSSH compare sans tenir compte de la casse (`match.c`, `match_pattern`).
    func matches(_ candidate: String) -> Bool {
        Self.glob(pattern: Array(text.lowercased()), candidate: Array(candidate.lowercased()))
    }

    /// Glob itératif avec retour arrière sur `*`. Pas de `NSRegularExpression` : la sémantique
    /// d'OpenSSH n'est pas celle des expressions régulières, et la traduction serait un piège.
    static func glob(pattern: [Character], candidate: [Character]) -> Bool {
        var patternIndex = 0
        var candidateIndex = 0
        var lastStar = -1
        var resumeFrom = 0

        while candidateIndex < candidate.count {
            if patternIndex < pattern.count,
               pattern[patternIndex] == "?" || pattern[patternIndex] == candidate[candidateIndex] {
                patternIndex += 1
                candidateIndex += 1
            } else if patternIndex < pattern.count, pattern[patternIndex] == "*" {
                lastStar = patternIndex
                resumeFrom = candidateIndex
                patternIndex += 1
            } else if lastStar >= 0 {
                patternIndex = lastStar + 1
                resumeFrom += 1
                candidateIndex = resumeFrom
            } else {
                return false
            }
        }

        while patternIndex < pattern.count, pattern[patternIndex] == "*" {
            patternIndex += 1
        }
        return patternIndex == pattern.count
    }

    /// Un candidat correspond à une liste s'il satisfait au moins un motif positif et aucun motif
    /// nié — une négation qui touche l'emporte toujours, comme dans OpenSSH.
    static func matchList(_ patterns: [SSHPattern], _ candidate: String) -> Bool {
        var matchedPositive = false
        for pattern in patterns {
            guard pattern.matches(candidate) else { continue }
            if pattern.isNegated { return false }
            matchedPositive = true
        }
        return matchedPositive
    }
}

/// Une option `mot-clé arguments`.
struct SSHConfigOption: Equatable, Sendable {
    /// Conservé tel qu'écrit par l'utilisateur, pour pouvoir le réafficher sans le déformer.
    var keyword: String
    var arguments: [String]
    var origin: SSHConfigOrigin

    /// Clé de comparaison : OpenSSH ignore la casse des mots-clés.
    var key: String { keyword.lowercased() }
}

/// Critère d'un bloc `Match`.
struct SSHMatchCriterion: Equatable, Sendable {
    enum Keyword: String, Equatable, Sendable, CaseIterable {
        case all, canonical, final, exec, host, originalhost, user, localuser, tagged, localnetwork

        /// Vrai si Termix sait trancher le critère sans exécuter de commande ni résoudre de nom.
        var isEvaluable: Bool {
            switch self {
            case .all, .host, .originalhost, .user, .localuser: true
            case .canonical, .final, .exec, .tagged, .localnetwork: false
            }
        }
    }

    var keyword: Keyword
    var patterns: [SSHPattern]
}

/// Un bloc de configuration : les options qui suivent un `Host`, un `Match`, ou le préambule.
struct SSHConfigSection: Equatable, Sendable {
    enum Kind: Equatable, Sendable {
        /// Options écrites avant tout `Host`/`Match`. Elles s'appliquent à tous les hôtes — et,
        /// étant en tête, elles gagnent sur tout le reste, d'où l'usage de les mettre en fin de
        /// fichier.
        case preamble
        case host([SSHPattern])
        case match([SSHMatchCriterion])
    }

    var kind: Kind
    var options: [SSHConfigOption] = []
    var origin: SSHConfigOrigin
}

/// Ce que l'analyse n'a pas su faire, sans pour autant abandonner.
struct SSHConfigDiagnostic: Equatable, Sendable, CustomStringConvertible {
    enum Kind: Equatable, Sendable {
        case emptyHostPatterns
        case emptyMatchCriteria
        case unknownMatchCriterion(String)
        case unterminatedQuote
        case includeNotFound(String)
        case includeTooDeep(String)
        case includeCycle(String)
        case optionWithoutArguments(String)
    }

    var kind: Kind
    var origin: SSHConfigOrigin

    var description: String {
        let detail = switch kind {
        case .emptyHostPatterns: "« Host » sans motif"
        case .emptyMatchCriteria: "« Match » sans critère"
        case let .unknownMatchCriterion(name): "critère « Match \(name) » inconnu"
        case .unterminatedQuote: "guillemet non fermé"
        case let .includeNotFound(path): "« Include \(path) » ne correspond à aucun fichier"
        case let .includeTooDeep(path): "« Include \(path) » dépasse la profondeur maximale"
        case let .includeCycle(path): "« Include \(path) » boucle sur un fichier déjà inclus"
        case let .optionWithoutArguments(keyword): "« \(keyword) » sans argument"
        }
        return "\(origin) : \(detail)"
    }
}

/// Un `ssh_config` analysé, `Include` déjà dépliés.
///
/// L'analyse est **tolérante** : une ligne qu'on ne comprend pas produit un diagnostic, jamais une
/// erreur fatale. Refuser un fichier entier parce qu'une ligne est exotique cacherait à
/// l'utilisateur les quarante hôtes qui, eux, sont parfaitement lisibles. Et de toute façon la
/// connexion passe par `/usr/bin/ssh`, qui fait sa propre résolution : la nôtre est informative.
struct SSHConfig: Equatable, Sendable {
    var sections: [SSHConfigSection] = []
    var diagnostics: [SSHConfigDiagnostic] = []
    /// Fichiers effectivement lus, dans l'ordre — le principal puis ses `Include`.
    var visitedPaths: [String] = []
    /// Directives `Include` rencontrées, conservées telles quelles.
    ///
    /// Le dépliage suffirait à résoudre les options, mais pas à répondre à la question que se pose
    /// `SSHConfigWriter` : « le fichier de Termix est-il déjà inclus, et depuis où ? »
    var includes: [SSHIncludeDirective] = []

    /// Mots-clés qui s'accumulent au lieu d'être figés par la première occurrence.
    ///
    /// OpenSSH garde la première valeur de chaque option, sauf pour celles-ci, dont toutes les
    /// occurrences sont retenues et essayées dans l'ordre.
    static let multiValuedKeywords: Set<String> = [
        "identityfile", "certificatefile", "localforward", "remoteforward",
        "dynamicforward", "sendenv", "setenv", "permitremoteopen",
    ]

    /// Alias déclarés et directement connectables, dans l'ordre du fichier, dédoublonnés.
    ///
    /// Un motif à joker (`Host prod-*`) ou nié n'est pas un alias : on ne peut pas s'y connecter.
    var declaredHosts: [SSHDeclaredHost] {
        var seen = Set<String>()
        var result: [SSHDeclaredHost] = []
        for section in sections {
            guard case let .host(patterns) = section.kind else { continue }
            for pattern in patterns where !pattern.hasWildcard && !pattern.isNegated {
                guard seen.insert(pattern.text.lowercased()).inserted else { continue }
                result.append(SSHDeclaredHost(
                    alias: pattern.text,
                    origin: section.origin,
                    otherPatterns: patterns.filter { $0 != pattern }.map(\.text)
                ))
            }
        }
        return result
    }

    /// Options effectives pour un alias.
    ///
    /// - Parameter localUser: nom d'utilisateur local, pour les critères `Match localuser`. Passé
    ///   en paramètre plutôt que lu ici afin que le type reste pur et rejouable en test.
    func resolve(alias: String, localUser: String) -> ResolvedSSHHost {
        var resolved = ResolvedSSHHost(alias: alias)

        for section in sections {
            switch section.kind {
            case .preamble:
                break
            case let .host(patterns):
                guard SSHPattern.matchList(patterns, alias) else { continue }
            case let .match(criteria):
                switch evaluate(criteria, alias: alias, localUser: localUser, resolved: resolved) {
                case .matches: break
                case .doesNotMatch: continue
                case .undecidable:
                    resolved.skippedMatchBlocks.append(section.origin)
                    continue
                }
            }

            for option in section.options {
                if Self.multiValuedKeywords.contains(option.key) {
                    resolved.options[option.key, default: []] += option.arguments
                    resolved.origins[option.key, default: []].append(option.origin)
                } else if resolved.options[option.key] == nil {
                    // Premier arrivé, premier servi : c'est la règle d'OpenSSH, et c'est le piège
                    // le plus courant pour qui écrit un ssh_config.
                    resolved.options[option.key] = option.arguments
                    resolved.origins[option.key] = [option.origin]
                }
            }
        }

        return resolved
    }

    private enum MatchOutcome { case matches, doesNotMatch, undecidable }

    private func evaluate(
        _ criteria: [SSHMatchCriterion],
        alias: String,
        localUser: String,
        resolved: ResolvedSSHHost
    ) -> MatchOutcome {
        guard !criteria.isEmpty else { return .doesNotMatch }

        for criterion in criteria {
            guard criterion.keyword.isEvaluable else { return .undecidable }

            let candidate = switch criterion.keyword {
            case .all: ""
            case .host: resolved.hostName ?? alias
            case .originalhost: alias
            case .user: resolved.user ?? localUser
            case .localuser: localUser
            default: ""
            }

            if criterion.keyword == .all { continue }
            guard SSHPattern.matchList(criterion.patterns, candidate) else { return .doesNotMatch }
        }
        return .matches
    }
}

/// Une ligne `Include`, avec ce qu'elle a effectivement désigné.
struct SSHIncludeDirective: Equatable, Sendable {
    /// Arguments écrits par l'utilisateur, avant expansion.
    var arguments: [String]
    /// Chemins absolus effectivement lus.
    var resolvedPaths: [String]
    var origin: SSHConfigOrigin
}

/// Un alias trouvé dans un `ssh_config`.
struct SSHDeclaredHost: Equatable, Sendable, Identifiable {
    var alias: String
    var origin: SSHConfigOrigin
    /// Autres motifs déclarés sur la même ligne `Host`.
    var otherPatterns: [String]

    var id: String { alias }
}

/// Options effectives d'un hôte, telles que Termix les comprend.
struct ResolvedSSHHost: Equatable, Sendable {
    var alias: String
    /// Clés en minuscules.
    var options: [String: [String]] = [:]
    var origins: [String: [SSHConfigOrigin]] = [:]
    /// Blocs `Match` rencontrés qu'on n'a pas su trancher (`exec`, `canonical`, `final`…).
    /// Leur présence signale que la résolution affichée peut être incomplète.
    var skippedMatchBlocks: [SSHConfigOrigin] = []

    var isComplete: Bool { skippedMatchBlocks.isEmpty }

    func first(_ keyword: String) -> String? { options[keyword.lowercased()]?.first }
    func all(_ keyword: String) -> [String] { options[keyword.lowercased()] ?? [] }

    var hostName: String? { first("hostname") }
    var user: String? { first("user") }
    var port: Int? { first("port").flatMap(Int.init) }
    var identityFiles: [String] { all("identityfile") }
    var proxyJump: String? { first("proxyjump") }

    /// Cible réelle de la connexion : `HostName` s'il est défini, sinon l'alias lui-même.
    var effectiveHostName: String { hostName ?? alias }
}
