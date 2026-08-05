import Testing
@testable import Termix

@Suite("SnippetTemplate")
struct SnippetTemplateTests {

    // MARK: - Repérage des variables

    @Test("Variables dans l'ordre d'apparition, sans doublon")
    func variablesInOrder() {
        let body = "ssh {{hôte}} -- systemctl restart {{service}} && echo {{service}}"
        #expect(SnippetTemplate.variables(in: body) == ["hôte", "service"])
    }

    @Test("Les espaces autour du nom sont ignorés")
    func trimmedNames() {
        #expect(SnippetTemplate.variables(in: "tail -f {{ fichier }}") == ["fichier"])
    }

    @Test("Un corps sans variable n'en déclare aucune")
    func noVariables() {
        #expect(SnippetTemplate.variables(in: "uptime").isEmpty)
    }

    @Test("Une accolade jamais refermée n'est pas une variable")
    func unclosedPlaceholder() {
        #expect(SnippetTemplate.variables(in: "echo {{oups").isEmpty)
        #expect(SnippetTemplate.render("echo {{oups", with: ["oups": "x"]) == "echo {{oups")
    }

    @Test("Un trou sans nom est du texte")
    func emptyPlaceholder() {
        #expect(SnippetTemplate.variables(in: "echo {{}} {{  }}").isEmpty)
        #expect(SnippetTemplate.render("echo {{}}", with: [:]) == "echo {{}}")
    }

    // MARK: - Substitution

    @Test("Substitution simple, y compris répétée")
    func substitution() {
        let body = "systemctl restart {{service}} && systemctl status {{service}}"
        #expect(SnippetTemplate.render(body, with: ["service": "nginx"]) ==
                "systemctl restart nginx && systemctl status nginx")
    }

    @Test("Deux variables collées")
    func adjacentPlaceholders() {
        #expect(SnippetTemplate.render("{{a}}{{b}}", with: ["a": "x", "b": "y"]) == "xy")
    }

    /// Un `rm -rf {{chemin}}` devenu `rm -rf ` est bien pire que la commande qui échoue.
    @Test("Une variable sans valeur reste visible")
    func missingValueStaysVisible() {
        #expect(SnippetTemplate.render("rm -rf {{chemin}}", with: [:]) == "rm -rf {{chemin}}")
        #expect(SnippetTemplate.render("rm -rf {{chemin}}", with: ["chemin": ""]) ==
                "rm -rf {{chemin}}")
    }

    @Test("La substitution ne se relit pas elle-même")
    func singlePass() {
        let rendered = SnippetTemplate.render(
            "echo {{a}}", with: ["a": "{{b}}", "b": "surprise"]
        )
        #expect(rendered == "echo {{b}}")
    }

    @Test("Le texte autour est conservé au caractère près")
    func surroundingTextPreserved() {
        let body = "  cd {{dir}} && ls -la # note\n"
        #expect(SnippetTemplate.render(body, with: ["dir": "/var/log"]) ==
                "  cd /var/log && ls -la # note\n")
    }

    @Test("Accents et espaces dans les valeurs traversent intacts")
    func unicodeValues() {
        #expect(SnippetTemplate.render("echo {{msg}}", with: ["msg": "café ☕"]) ==
                "echo café ☕")
    }

    @Test("Le snippet expose ses variables")
    func snippetExposesVariables() {
        let snippet = Snippet(name: "Redémarrage", body: "systemctl restart {{service}}")
        #expect(snippet.variables == ["service"])
    }
}

@Suite("FuzzyMatch")
struct FuzzyMatchTests {

    @Test("Une saisie vide correspond à tout")
    func emptyQuery() {
        #expect(FuzzyMatch.score("", in: "web-01") == 0)
    }

    @Test("Sous-suite reconnue")
    func subsequence() {
        #expect(FuzzyMatch.score("wb", in: "web-01") != nil)
        #expect(FuzzyMatch.score("w01", in: "web-01") != nil)
    }

    @Test("Lettres absentes ou dans le désordre : pas de correspondance")
    func noMatch() {
        #expect(FuzzyMatch.score("xyz", in: "web-01") == nil)
        #expect(FuzzyMatch.score("bw", in: "web-01") == nil)
    }

    @Test("Insensible à la casse et aux accents")
    func caseAndDiacriticInsensitive() {
        #expect(FuzzyMatch.score("CAFE", in: "café-prod") != nil)
        #expect(FuzzyMatch.score("déploi", in: "Deploiement") != nil)
    }

    @Test("Un début de mot l'emporte sur une lettre au milieu")
    func wordStartWins() throws {
        let atWordStart = try #require(FuzzyMatch.score("db", in: "docker-build"))
        let inTheMiddle = try #require(FuzzyMatch.score("db", in: "adbmonitor"))
        #expect(atWordStart > inTheMiddle)
    }

    @Test("Un préfixe l'emporte sur une correspondance éparpillée")
    func prefixWins() throws {
        let prefix = try #require(FuzzyMatch.score("web", in: "web-01"))
        let scattered = try #require(FuzzyMatch.score("web", in: "w-e-b-serveur"))
        #expect(prefix > scattered)
    }

    @Test("Des lettres consécutives valent mieux qu'espacées")
    func consecutiveWins() throws {
        let consecutive = try #require(FuzzyMatch.score("prod", in: "prod-db"))
        let spaced = try #require(FuzzyMatch.score("prod", in: "p.r.o.d"))
        #expect(consecutive > spaced)
    }

    @Test("Un libellé vide ne correspond à rien")
    func emptyCandidate() {
        #expect(FuzzyMatch.score("a", in: "") == nil)
    }
}
