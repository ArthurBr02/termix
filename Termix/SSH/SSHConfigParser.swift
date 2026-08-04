import Foundation

/// Accès aux fichiers, pour déplier les `Include`.
///
/// Abstrait afin que `SSHConfigParser` reste un type pur, éprouvable sur un corpus en mémoire sans
/// jamais toucher au `~/.ssh` de qui exécute les tests.
protocol SSHConfigFileLoader: Sendable {
    /// Contenu d'un fichier, ou `nil` s'il n'existe pas ou n'est pas lisible.
    func contents(atPath path: String) -> String?
    /// Chemins correspondant à un motif, triés. Sans joker, renvoie le chemin s'il existe.
    func expand(glob pattern: String) -> [String]
}

/// Analyseur de `ssh_config`.
///
/// Suit la sémantique d'OpenSSH sur les points qui comptent : mots-clés insensibles à la casse,
/// séparateur `=` toléré après le seul mot-clé, guillemets, motifs à jokers et négation, `Include`
/// déplié sur place. Voir `SSHConfig` pour la tolérance aux erreurs et la règle du premier arrivé.
enum SSHConfigParser {
    /// OpenSSH s'arrête à 16 niveaux d'inclusion ; on garde la même limite.
    static let maximumIncludeDepth = 16

    /// - Parameters:
    ///   - text: contenu du fichier principal.
    ///   - path: son chemin, pour les origines et la résolution des `Include` relatifs.
    ///   - loader: accès aux fichiers inclus. Sans lui, les `Include` sont signalés et ignorés.
    ///   - includeBase: dossier de référence des `Include` relatifs. `~/.ssh` pour une config
    ///     utilisateur, `/etc/ssh` pour la config système — c'est la règle d'OpenSSH.
    static func parse(
        text: String,
        path: String,
        loader: SSHConfigFileLoader? = nil,
        includeBase: String = "~/.ssh"
    ) -> SSHConfig {
        var state = ParseState(loader: loader, includeBase: includeBase)
        state.consume(text: text, path: path, depth: 0)
        state.closeSection()
        return SSHConfig(
            sections: state.sections,
            diagnostics: state.diagnostics,
            visitedPaths: state.visitedPaths,
            includes: state.includes
        )
    }

    // MARK: - État d'analyse

    private struct ParseState {
        let loader: SSHConfigFileLoader?
        let includeBase: String

        var sections: [SSHConfigSection] = []
        var diagnostics: [SSHConfigDiagnostic] = []
        var visitedPaths: [String] = []
        var includes: [SSHIncludeDirective] = []
        /// Chaîne d'inclusion en cours, pour détecter les cycles.
        var includeChain: [String] = []
        var current: SSHConfigSection?

        mutating func closeSection() {
            if let current { sections.append(current) }
            current = nil
        }

        /// Ouvre le préambule à la demande : la plupart des fichiers commencent directement par un
        /// `Host`, inutile d'y ajouter une section vide.
        mutating func openPreambleIfNeeded(origin: SSHConfigOrigin) {
            guard current == nil else { return }
            current = SSHConfigSection(kind: .preamble, origin: origin)
        }

        mutating func consume(text: String, path: String, depth: Int) {
            visitedPaths.append(path)
            includeChain.append(path)
            defer { includeChain.removeLast() }

            for (index, rawLine) in text.split(separator: "\n", omittingEmptySubsequences: false).enumerated() {
                let origin = SSHConfigOrigin(path: path, line: index + 1)
                let line = Tokenizer.tokenize(String(rawLine))

                if line.unterminatedQuote {
                    diagnostics.append(SSHConfigDiagnostic(kind: .unterminatedQuote, origin: origin))
                }
                guard let keyword = line.keyword else { continue }

                switch keyword.lowercased() {
                case "host":
                    closeSection()
                    let patterns = splitPatterns(line.arguments)
                    if patterns.isEmpty {
                        diagnostics.append(SSHConfigDiagnostic(kind: .emptyHostPatterns, origin: origin))
                    }
                    current = SSHConfigSection(kind: .host(patterns), origin: origin)

                case "match":
                    closeSection()
                    let criteria = parseMatchCriteria(line.arguments, origin: origin)
                    if criteria.isEmpty {
                        diagnostics.append(SSHConfigDiagnostic(kind: .emptyMatchCriteria, origin: origin))
                    }
                    current = SSHConfigSection(kind: .match(criteria), origin: origin)

                case "include":
                    // OpenSSH déplie l'inclusion sur place : un `Host` du fichier inclus change le
                    // bloc courant, et ce changement survit au retour dans le fichier appelant.
                    // Contre-intuitif, mais c'est le comportement réel — on le reproduit.
                    expandIncludes(line.arguments, origin: origin, depth: depth)

                default:
                    if line.arguments.isEmpty {
                        diagnostics.append(SSHConfigDiagnostic(
                            kind: .optionWithoutArguments(keyword), origin: origin
                        ))
                    }
                    openPreambleIfNeeded(origin: origin)
                    current?.options.append(SSHConfigOption(
                        keyword: keyword, arguments: line.arguments, origin: origin
                    ))
                }
            }
        }

        mutating func expandIncludes(_ arguments: [String], origin: SSHConfigOrigin, depth: Int) {
            var directive = SSHIncludeDirective(arguments: arguments, resolvedPaths: [], origin: origin)
            defer { includes.append(directive) }

            guard let loader else {
                diagnostics.append(SSHConfigDiagnostic(
                    kind: .includeNotFound(arguments.joined(separator: " ")), origin: origin
                ))
                return
            }
            guard depth < SSHConfigParser.maximumIncludeDepth else {
                diagnostics.append(SSHConfigDiagnostic(
                    kind: .includeTooDeep(arguments.joined(separator: " ")), origin: origin
                ))
                return
            }

            for argument in arguments {
                let matches = loader.expand(glob: SSHConfigParser.resolveIncludePath(argument, base: includeBase))
                if matches.isEmpty {
                    diagnostics.append(SSHConfigDiagnostic(kind: .includeNotFound(argument), origin: origin))
                    continue
                }
                for match in matches {
                    guard !includeChain.contains(match) else {
                        diagnostics.append(SSHConfigDiagnostic(kind: .includeCycle(match), origin: origin))
                        continue
                    }
                    guard let contents = loader.contents(atPath: match) else {
                        diagnostics.append(SSHConfigDiagnostic(kind: .includeNotFound(match), origin: origin))
                        continue
                    }
                    directive.resolvedPaths.append(match)
                    consume(text: contents, path: match, depth: depth + 1)
                }
            }
        }

        func splitPatterns(_ arguments: [String]) -> [SSHPattern] {
            // Les motifs se séparent par des espaces, et OpenSSH accepte aussi la virgule dans une
            // liste de motifs.
            arguments
                .flatMap { $0.split(separator: ",") }
                .map { SSHPattern(String($0)) }
                .filter { !$0.text.isEmpty }
        }

        mutating func parseMatchCriteria(
            _ arguments: [String], origin: SSHConfigOrigin
        ) -> [SSHMatchCriterion] {
            var criteria: [SSHMatchCriterion] = []
            var index = 0
            while index < arguments.count {
                let name = arguments[index].lowercased()
                guard let keyword = SSHMatchCriterion.Keyword(rawValue: name) else {
                    diagnostics.append(SSHConfigDiagnostic(
                        kind: .unknownMatchCriterion(arguments[index]), origin: origin
                    ))
                    // Critère inconnu : on ne peut plus savoir si le mot suivant est son argument
                    // ou un autre critère. On abandonne le bloc plutôt que de deviner.
                    return []
                }
                index += 1

                // `all`, `canonical` et `final` ne prennent pas d'argument.
                let takesArgument = ![.all, .canonical, .final].contains(keyword)
                var patterns: [SSHPattern] = []
                if takesArgument, index < arguments.count {
                    patterns = splitPatterns([arguments[index]])
                    index += 1
                }
                criteria.append(SSHMatchCriterion(keyword: keyword, patterns: patterns))
            }
            return criteria
        }
    }

    // MARK: - Chemins

    /// `~` étendu, chemins relatifs rapportés au dossier de référence.
    static func resolveIncludePath(_ path: String, base: String) -> String {
        if path.hasPrefix("~") {
            return (path as NSString).expandingTildeInPath
        }
        if path.hasPrefix("/") {
            return path
        }
        let expandedBase = (base as NSString).expandingTildeInPath
        return (expandedBase as NSString).appendingPathComponent(path)
    }

    // MARK: - Découpage d'une ligne

    /// Découpe une ligne en mot-clé et arguments.
    ///
    /// Reproduit `strdelim` d'OpenSSH : le **mot-clé** se termine sur une espace, un guillemet ou
    /// un `=` ; les **arguments**, eux, ne se coupent que sur les espaces et les guillemets. C'est
    /// ce qui fait que `Port=22` marche et que `SetEnv FOO=bar` ne se coupe pas en deux.
    enum Tokenizer {
        struct Line {
            var keyword: String?
            var arguments: [String] = []
            var unterminatedQuote = false
        }

        static func tokenize(_ raw: String) -> Line {
            var line = Line()
            let characters = Array(raw)
            var index = 0

            func skipWhitespace() {
                while index < characters.count, characters[index] == " " || characters[index] == "\t"
                    || characters[index] == "\r" {
                    index += 1
                }
            }

            skipWhitespace()
            guard index < characters.count, characters[index] != "#" else { return line }

            // Mot-clé : coupé aussi par `=`.
            var keyword = ""
            while index < characters.count {
                let character = characters[index]
                if character == " " || character == "\t" || character == "\r"
                    || character == "=" || character == "\"" { break }
                keyword.append(character)
                index += 1
            }
            guard !keyword.isEmpty else { return line }
            line.keyword = keyword

            // Un unique `=` facultatif entre le mot-clé et le premier argument.
            skipWhitespace()
            if index < characters.count, characters[index] == "=" {
                index += 1
                skipWhitespace()
            }

            while index < characters.count {
                skipWhitespace()
                guard index < characters.count else { break }

                // Un `#` en début de mot ouvre un commentaire. OpenSSH ne coupe qu'en début de
                // ligne ; on est plus permissif, parce que « Port 22 # perso » est trop répandu
                // pour être traité comme un argument. Écart assumé et sans conséquence : la
                // connexion réelle passe par /usr/bin/ssh.
                if characters[index] == "#" { break }

                if characters[index] == "\"" {
                    index += 1
                    var quoted = ""
                    var closed = false
                    while index < characters.count {
                        if characters[index] == "\"" {
                            closed = true
                            index += 1
                            break
                        }
                        quoted.append(characters[index])
                        index += 1
                    }
                    if !closed { line.unterminatedQuote = true }
                    line.arguments.append(quoted)
                } else {
                    var argument = ""
                    while index < characters.count {
                        let character = characters[index]
                        if character == " " || character == "\t" || character == "\r"
                            || character == "\"" { break }
                        argument.append(character)
                        index += 1
                    }
                    if !argument.isEmpty { line.arguments.append(argument) }
                }
            }

            return line
        }
    }
}

/// Lecteur de fichiers réel, adossé au système de fichiers.
struct FileSystemSSHConfigLoader: SSHConfigFileLoader {
    func contents(atPath path: String) -> String? {
        try? String(contentsOfFile: path, encoding: .utf8)
    }

    func expand(glob pattern: String) -> [String] {
        guard pattern.contains("*") || pattern.contains("?") || pattern.contains("[") else {
            return FileManager.default.fileExists(atPath: pattern) ? [pattern] : []
        }

        // `glob(3)` plutôt qu'un parcours manuel : c'est exactement ce qu'utilise OpenSSH, donc
        // les cas tordus (classes de caractères, tri) se comportent pareil.
        var result = glob_t()
        defer { globfree(&result) }
        guard glob(pattern, GLOB_NOSORT, nil, &result) == 0 else { return [] }

        var paths: [String] = []
        for index in 0..<Int(result.gl_pathc) {
            guard let entry = result.gl_pathv[index] else { continue }
            paths.append(String(cString: entry))
        }
        return paths.sorted()
    }
}
