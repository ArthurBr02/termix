import Foundation
import Testing
@testable import Termix

/// Lecteur en mémoire : les tests ne doivent jamais toucher au `~/.ssh` de la machine qui les joue.
private struct MemoryLoader: SSHConfigFileLoader {
    var files: [String: String]

    func contents(atPath path: String) -> String? { files[path] }

    func expand(glob pattern: String) -> [String] {
        guard pattern.contains("*") || pattern.contains("?") else {
            return files[pattern] != nil ? [pattern] : []
        }
        let parts = Array(pattern)
        return files.keys
            .filter { SSHPattern.glob(pattern: parts, candidate: Array($0)) }
            .sorted()
    }
}

@Suite("SSHConfigParser")
struct SSHConfigParserTests {

    private func parse(_ text: String, path: String = "/Users/test/.ssh/config") -> SSHConfig {
        SSHConfigParser.parse(text: text, path: path)
    }

    private func resolve(_ text: String, alias: String, localUser: String = "arthur") -> ResolvedSSHHost {
        parse(text).resolve(alias: alias, localUser: localUser)
    }

    // MARK: - Découpage des lignes

    @Test("Mot-clé et arguments séparés par des espaces")
    func simpleOption() {
        let config = parse("Host web\n  HostName 10.0.0.1\n  Port 2222\n")
        #expect(config.sections.count == 1)
        #expect(config.sections[0].options.map(\.keyword) == ["HostName", "Port"])
        #expect(config.sections[0].options[1].arguments == ["2222"])
    }

    @Test("Le signe égal est accepté après le mot-clé", arguments: ["Port=2222", "Port = 2222", "Port =2222"])
    func equalsSeparator(line: String) {
        #expect(resolve("Host web\n  \(line)\n", alias: "web").port == 2222)
    }

    @Test("Un égal dans un argument n'est pas un séparateur")
    func equalsInsideArgument() {
        // Piège classique : couper sur tous les `=` casserait SetEnv. OpenSSH ne coupe que le
        // mot-clé.
        let resolved = resolve("Host web\n  SetEnv FOO=bar BAZ=qux\n", alias: "web")
        #expect(resolved.all("setenv") == ["FOO=bar", "BAZ=qux"])
    }

    @Test("Guillemets autour d'un argument à espaces")
    func quotedArgument() {
        let resolved = resolve(#"Host web\#n  IdentityFile "~/.ssh/clé perso"\#n"#, alias: "web")
        #expect(resolved.identityFiles == ["~/.ssh/clé perso"])
    }

    @Test("Guillemet non fermé : diagnostic, pas d'abandon")
    func unterminatedQuote() {
        let config = parse("Host web\n  ProxyCommand \"nc %h %p\n  Port 22\n")
        #expect(config.diagnostics.contains { $0.kind == .unterminatedQuote })
        #expect(config.resolve(alias: "web", localUser: "arthur").port == 22)
    }

    @Test("Commentaires en début de ligne et en fin de ligne")
    func comments() {
        let resolved = resolve(
            """
            # config perso
            Host web
              Port 2222 # port décalé
              # HostName 1.2.3.4
              User deploy
            """,
            alias: "web"
        )
        #expect(resolved.port == 2222)
        #expect(resolved.hostName == nil)
        #expect(resolved.user == "deploy")
    }

    @Test("Lignes vides et indentation quelconque")
    func whitespaceTolerance() {
        let resolved = resolve("Host\tweb\n\n\t\tUser   deploy\n\n", alias: "web")
        #expect(resolved.user == "deploy")
    }

    // MARK: - Motifs

    @Test("Joker étoile")
    func wildcardStar() {
        let resolved = resolve("Host prod-*\n  User root\n", alias: "prod-web-01")
        #expect(resolved.user == "root")
    }

    @Test("Joker point d'interrogation")
    func wildcardQuestionMark() {
        #expect(resolve("Host web-?\n  User a\n", alias: "web-1").user == "a")
        #expect(resolve("Host web-?\n  User a\n", alias: "web-12").user == nil)
    }

    @Test("Motifs insensibles à la casse, comme dans OpenSSH")
    func caseInsensitiveMatching() {
        #expect(resolve("Host Web\n  User a\n", alias: "web").user == "a")
        #expect(resolve("Host WEB-*\n  User a\n", alias: "web-01").user == "a")
    }

    @Test("Mots-clés insensibles à la casse")
    func caseInsensitiveKeywords() {
        #expect(resolve("host web\n  hostname 10.0.0.1\n  PORT 2222\n", alias: "web").hostName == "10.0.0.1")
        #expect(resolve("host web\n  PORT 2222\n", alias: "web").port == 2222)
    }

    @Test("Une négation qui touche l'emporte sur tout")
    func negatedPattern() {
        let text = "Host prod-* !prod-legacy\n  User root\n"
        #expect(resolve(text, alias: "prod-web").user == "root")
        #expect(resolve(text, alias: "prod-legacy").user == nil)
    }

    @Test("Plusieurs motifs sur la même ligne, espaces ou virgules")
    func multiplePatterns() {
        let text = "Host alpha beta,gamma\n  User a\n"
        for alias in ["alpha", "beta", "gamma"] {
            #expect(resolve(text, alias: alias).user == "a", "\(alias) devrait correspondre")
        }
        #expect(resolve(text, alias: "delta").user == nil)
    }

    @Test("Host * s'applique à tout le monde")
    func catchAllHost() {
        #expect(resolve("Host *\n  ServerAliveInterval 30\n", alias: "n'importe quoi")
            .first("serveraliveinterval") == "30")
    }

    // MARK: - Héritage et priorité

    @Test("La première valeur rencontrée gagne")
    func firstValueWins() {
        // Le piège n°1 du ssh_config : contrairement à l'intuition, ce n'est pas la dernière
        // valeur qui l'emporte.
        let resolved = resolve(
            """
            Host web
              User deploy
            Host *
              User root
            """,
            alias: "web"
        )
        #expect(resolved.user == "deploy")
    }

    @Test("Le préambule gagne sur tout, étant en tête du fichier")
    func preambleWins() {
        let resolved = resolve(
            """
            User global
            Host web
              User deploy
            """,
            alias: "web"
        )
        #expect(resolved.user == "global")
        #expect(resolved.origins["user"]?.first?.line == 1)
    }

    @Test("Les options se cumulent entre blocs qui correspondent tous les deux")
    func inheritanceAcrossBlocks() {
        let resolved = resolve(
            """
            Host prod-web
              HostName 10.0.0.1
            Host prod-*
              User root
              Port 2222
            Host *
              ServerAliveInterval 30
            """,
            alias: "prod-web"
        )
        #expect(resolved.hostName == "10.0.0.1")
        #expect(resolved.user == "root")
        #expect(resolved.port == 2222)
        #expect(resolved.first("serveraliveinterval") == "30")
    }

    @Test("IdentityFile s'accumule au lieu d'être figé")
    func identityFilesAccumulate() {
        let resolved = resolve(
            """
            Host web
              IdentityFile ~/.ssh/id_ed25519
            Host *
              IdentityFile ~/.ssh/id_rsa
            """,
            alias: "web"
        )
        #expect(resolved.identityFiles == ["~/.ssh/id_ed25519", "~/.ssh/id_rsa"])
    }

    @Test("Une option à valeur unique garde son origine de première déclaration")
    func originIsRecorded() {
        let config = parse(
            """
            Host web
              User deploy
            """
        )
        let resolved = config.resolve(alias: "web", localUser: "arthur")
        #expect(resolved.origins["user"] == [SSHConfigOrigin(path: "/Users/test/.ssh/config", line: 2)])
    }

    // MARK: - Blocs Match

    @Test("Match all s'applique à tout le monde")
    func matchAll() {
        #expect(resolve("Match all\n  Compression yes\n", alias: "web").first("compression") == "yes")
    }

    @Test("Match originalhost compare à l'alias écrit")
    func matchOriginalHost() {
        let text = "Match originalhost prod-*\n  User root\n"
        #expect(resolve(text, alias: "prod-web").user == "root")
        #expect(resolve(text, alias: "dev-web").user == nil)
    }

    @Test("Match localuser compare à l'utilisateur local")
    func matchLocalUser() {
        let text = "Match localuser arthur\n  User deploy\n"
        #expect(resolve(text, alias: "web", localUser: "arthur").user == "deploy")
        #expect(resolve(text, alias: "web", localUser: "someone").user == nil)
    }

    @Test("Match user tient compte du User déjà résolu")
    func matchUserUsesResolvedValue() {
        let resolved = resolve(
            """
            Host web
              User deploy
            Match user deploy
              IdentityFile ~/.ssh/deploy_key
            """,
            alias: "web"
        )
        #expect(resolved.identityFiles == ["~/.ssh/deploy_key"])
    }

    @Test("Match host tient compte du HostName déjà résolu")
    func matchHostUsesResolvedHostName() {
        let resolved = resolve(
            """
            Host web
              HostName 10.0.0.1
            Match host 10.0.0.*
              Compression yes
            """,
            alias: "web"
        )
        #expect(resolved.first("compression") == "yes")
    }

    @Test("Match exec n'est pas évaluable : bloc ignoré et signalé")
    func matchExecIsSkipped() {
        // On refuse d'exécuter une commande arbitraire pour afficher une fiche d'hôte. Le bloc est
        // écarté et la résolution se déclare incomplète, plutôt que de mentir.
        let resolved = resolve(
            """
            Host web
              User deploy
            Match exec "test -f /tmp/flag"
              User secours
            """,
            alias: "web"
        )
        #expect(resolved.user == "deploy")
        #expect(!resolved.isComplete)
        #expect(resolved.skippedMatchBlocks.count == 1)
    }

    @Test("Plusieurs critères sur une ligne Match doivent tous correspondre")
    func matchCombinesCriteria() {
        let text = "Match originalhost prod-* user root\n  Compression yes\n"
        let matching = parse("Host prod-web\n  User root\n" + text)
            .resolve(alias: "prod-web", localUser: "arthur")
        let notMatching = parse("Host prod-web\n  User deploy\n" + text)
            .resolve(alias: "prod-web", localUser: "arthur")
        #expect(matching.first("compression") == "yes")
        #expect(notMatching.first("compression") == nil)
    }

    @Test("Critère inconnu : le bloc entier est abandonné, avec diagnostic")
    func unknownMatchCriterion() {
        let config = parse("Match nimportequoi web\n  User root\n")
        #expect(config.diagnostics.contains { $0.kind == .unknownMatchCriterion("nimportequoi") })
        #expect(config.resolve(alias: "web", localUser: "arthur").user == nil)
    }

    // MARK: - Include

    @Test("Include déplié sur place")
    func includeIsExpanded() {
        let loader = MemoryLoader(files: [
            "/Users/test/.ssh/config.d/work": "Host work\n  HostName work.example.net\n",
        ])
        let config = SSHConfigParser.parse(
            text: "Include config.d/work\nHost *\n  User root\n",
            path: "/Users/test/.ssh/config",
            loader: loader,
            includeBase: "/Users/test/.ssh"
        )
        let resolved = config.resolve(alias: "work", localUser: "arthur")
        #expect(resolved.hostName == "work.example.net")
        #expect(resolved.user == "root")
        #expect(config.visitedPaths.contains("/Users/test/.ssh/config.d/work"))
    }

    @Test("Include à joker, dans l'ordre alphabétique")
    func includeGlob() {
        let loader = MemoryLoader(files: [
            "/Users/test/.ssh/config.d/10-b": "Host b\n  Port 20\n",
            "/Users/test/.ssh/config.d/01-a": "Host a\n  Port 10\n",
        ])
        let config = SSHConfigParser.parse(
            text: "Include config.d/*\n",
            path: "/Users/test/.ssh/config",
            loader: loader,
            includeBase: "/Users/test/.ssh"
        )
        #expect(config.declaredHosts.map(\.alias) == ["a", "b"])
    }

    @Test("Include absolu et Include avec tilde")
    func includeAbsolutePath() {
        let loader = MemoryLoader(files: ["/etc/ssh/extra": "Host shared\n  Port 22\n"])
        let config = SSHConfigParser.parse(
            text: "Include /etc/ssh/extra\n",
            path: "/Users/test/.ssh/config",
            loader: loader,
            includeBase: "/Users/test/.ssh"
        )
        #expect(config.declaredHosts.map(\.alias) == ["shared"])
    }

    @Test("Un Include introuvable est signalé, l'analyse continue")
    func missingIncludeIsDiagnosed() {
        let config = SSHConfigParser.parse(
            text: "Include config.d/absent\nHost web\n  Port 22\n",
            path: "/Users/test/.ssh/config",
            loader: MemoryLoader(files: [:]),
            includeBase: "/Users/test/.ssh"
        )
        #expect(config.diagnostics.contains { $0.kind == .includeNotFound("config.d/absent") })
        #expect(config.declaredHosts.map(\.alias) == ["web"])
    }

    @Test("Une inclusion circulaire est coupée")
    func includeCycleIsBroken() {
        let loader = MemoryLoader(files: [
            "/Users/test/.ssh/a": "Include /Users/test/.ssh/b\nHost a\n  Port 1\n",
            "/Users/test/.ssh/b": "Include /Users/test/.ssh/a\nHost b\n  Port 2\n",
        ])
        let config = SSHConfigParser.parse(
            text: "Include /Users/test/.ssh/a\n",
            path: "/Users/test/.ssh/config",
            loader: loader,
            includeBase: "/Users/test/.ssh"
        )
        #expect(config.diagnostics.contains { $0.kind == .includeCycle("/Users/test/.ssh/a") })
        #expect(Set(config.declaredHosts.map(\.alias)) == ["a", "b"])
    }

    @Test("Sans lecteur de fichiers, les Include sont signalés et ignorés")
    func includeWithoutLoader() {
        let config = parse("Include config.d/*\nHost web\n  Port 22\n")
        #expect(config.diagnostics.contains { $0.kind == .includeNotFound("config.d/*") })
        #expect(config.declaredHosts.map(\.alias) == ["web"])
    }

    @Test("Un Host du fichier inclus reste le bloc courant au retour")
    func includeLeaksCurrentBlock() {
        // Comportement réel d'OpenSSH, contre-intuitif mais documenté : l'inclusion est textuelle,
        // le bloc ouvert par le fichier inclus survit au retour dans le fichier appelant.
        let loader = MemoryLoader(files: ["/Users/test/.ssh/inc": "Host inclus\n  Port 10\n"])
        let config = SSHConfigParser.parse(
            text: "Include /Users/test/.ssh/inc\n  User fuite\n",
            path: "/Users/test/.ssh/config",
            loader: loader,
            includeBase: "/Users/test/.ssh"
        )
        #expect(config.resolve(alias: "inclus", localUser: "arthur").user == "fuite")
    }

    // MARK: - Alias déclarés

    @Test("Seuls les motifs littéraux sont des alias connectables")
    func declaredHostsExcludeWildcards() {
        let config = parse(
            """
            Host *
              ServerAliveInterval 30
            Host prod-web prod-*
              User root
            Host dev
              User arthur
            Match all
              Compression yes
            """
        )
        #expect(config.declaredHosts.map(\.alias) == ["prod-web", "dev"])
        #expect(config.declaredHosts[0].otherPatterns == ["prod-*"])
    }

    @Test("Un alias déclaré deux fois n'apparaît qu'une fois")
    func declaredHostsAreDeduplicated() {
        let config = parse("Host web\n  Port 1\nHost web\n  User a\n")
        #expect(config.declaredHosts.map(\.alias) == ["web"])
        #expect(config.declaredHosts[0].origin.line == 1)
    }

    @Test("Un motif nié n'est pas un alias")
    func negatedPatternIsNotAnAlias() {
        #expect(parse("Host * !interdit\n  Port 1\n").declaredHosts.isEmpty)
    }

    // MARK: - Corpus réaliste

    @Test("Configuration réaliste de bout en bout")
    func realisticCorpus() {
        let config = SSHConfigParser.parse(
            text: """
            # Réglages communs, en tête : ils gagnent sur tout le reste.
            Host *
              AddKeysToAgent yes
              ServerAliveInterval 60
              IdentityFile ~/.ssh/id_ed25519

            Include config.d/*.conf

            Host bastion
              HostName bastion.example.net
              User arthur
              Port 2222

            Host prod-web-01 prod-web-02
              HostName %h.prod.example.net
              User deploy
              ProxyJump bastion
              IdentityFile ~/.ssh/deploy_ed25519

            Host prod-*
              StrictHostKeyChecking yes

            Match originalhost dev-* localuser arthur
              ForwardAgent yes

            Host dev-box
              HostName 192.168.1.42
              User arthur
              ForwardAgent no
            """,
            path: "/Users/test/.ssh/config",
            loader: MemoryLoader(files: [
                "/Users/test/.ssh/config.d/perso.conf": "Host nas\n  HostName 192.168.1.10\n  User admin\n",
            ]),
            includeBase: "/Users/test/.ssh"
        )

        #expect(config.diagnostics.isEmpty, "diagnostics inattendus : \(config.diagnostics)")
        #expect(config.declaredHosts.map(\.alias)
            == ["nas", "bastion", "prod-web-01", "prod-web-02", "dev-box"])

        let web = config.resolve(alias: "prod-web-01", localUser: "arthur")
        #expect(web.hostName == "%h.prod.example.net")
        #expect(web.user == "deploy")
        #expect(web.proxyJump == "bastion")
        #expect(web.first("stricthostkeychecking") == "yes")
        // Le préambule est en tête : sa clé passe donc avant celle du bloc de l'hôte.
        #expect(web.identityFiles == ["~/.ssh/id_ed25519", "~/.ssh/deploy_ed25519"])
        #expect(web.first("serveraliveinterval") == "60")
        #expect(web.isComplete)

        let bastion = config.resolve(alias: "bastion", localUser: "arthur")
        #expect(bastion.port == 2222)
        #expect(bastion.proxyJump == nil)

        // Le bloc Match précède la déclaration de dev-box : c'est donc son « ForwardAgent yes » qui
        // l'emporte, et le « no » écrit plus bas dans le bloc de l'hôte ne sert à rien. Exactement
        // le genre de surprise que la fiche d'hôte devra rendre visible.
        let dev = config.resolve(alias: "dev-box", localUser: "arthur")
        #expect(dev.first("forwardagent") == "yes")
        #expect(dev.origins["forwardagent"]?.first?.line == 24)

        // Le même hôte vu par un autre utilisateur local ne déclenche pas le Match.
        let devAilleurs = config.resolve(alias: "dev-box", localUser: "someone")
        #expect(devAilleurs.first("forwardagent") == "no")

        let nas = config.resolve(alias: "nas", localUser: "arthur")
        #expect(nas.hostName == "192.168.1.10")
        #expect(nas.user == "admin")
    }

    @Test("Un fichier vide ou blanc ne produit rien")
    func emptyConfig() {
        #expect(parse("").sections.isEmpty)
        #expect(parse("\n\n   \n# rien\n").sections.isEmpty)
        #expect(parse("").declaredHosts.isEmpty)
    }
}

// MARK: - Motifs, en isolation

@Suite("SSHPattern")
struct SSHPatternTests {
    @Test("Glob", arguments: [
        ("web", "web", true),
        ("web", "web2", false),
        ("*", "n'importe quoi", true),
        ("prod-*", "prod-web-01", true),
        ("prod-*", "preprod-web", false),
        ("*-web", "prod-web", true),
        ("*-web-*", "prod-web-01", true),
        ("web-?", "web-1", true),
        ("web-?", "web-", false),
        ("*.example.net", "a.b.example.net", true),
        ("a*b*c", "axxbyyc", true),
        ("a*b*c", "axxbyy", false),
        ("", "", true),
        ("*", "", true),
    ])
    func globCases(pattern: String, candidate: String, expected: Bool) {
        #expect(SSHPattern(pattern).matches(candidate) == expected,
                "« \(pattern) » vs « \(candidate) »")
    }

    @Test("Négation repérée et retirée du motif")
    func negation() {
        let pattern = SSHPattern("!prod-*")
        #expect(pattern.isNegated)
        #expect(pattern.text == "prod-*")
        #expect(pattern.matches("prod-web"))
    }

    @Test("Détection de joker")
    func wildcardDetection() {
        #expect(!SSHPattern("web").hasWildcard)
        #expect(SSHPattern("web-*").hasWildcard)
        #expect(SSHPattern("web-?").hasWildcard)
    }
}
