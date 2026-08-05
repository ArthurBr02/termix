import Testing
@testable import Termix

@Suite("OSC7Parser")
struct OSC7ParserTests {

    // MARK: - Formes nominales

    @Test("Hôte et chemin simples")
    func hostAndPath() {
        #expect(OSC7Parser.parse("file://web-01.example.net/var/www") ==
                HostDirectory(host: "web-01.example.net", path: "/var/www"))
    }

    @Test("Autorité vide — forme émise par la plupart des shells locaux")
    func emptyAuthority() {
        #expect(OSC7Parser.parse("file:///Users/arthur") ==
                HostDirectory(host: "", path: "/Users/arthur"))
    }

    @Test("Racine")
    func root() {
        #expect(OSC7Parser.parse("file://srv/") == HostDirectory(host: "srv", path: "/"))
    }

    @Test("Schéma insensible à la casse")
    func schemeCaseInsensitive() {
        #expect(OSC7Parser.parse("FiLe://srv/tmp") == HostDirectory(host: "srv", path: "/tmp"))
    }

    // MARK: - Encodage

    @Test("Espaces et accents pourcent-encodés")
    func percentEncodedPath() {
        #expect(OSC7Parser.parse("file://srv/home/ar%20thur/Caf%C3%A9%20%E2%98%95") ==
                HostDirectory(host: "srv", path: "/home/ar thur/Café ☕"))
    }

    @Test("UTF-8 brut non encodé — toléré, certains shells n'encodent pas")
    func rawUTF8Path() {
        #expect(OSC7Parser.parse("file://srv/home/Café") ==
                HostDirectory(host: "srv", path: "/home/Café"))
    }

    @Test("Hôte pourcent-encodé")
    func percentEncodedHost() {
        #expect(OSC7Parser.parse("file://mac%20d'arthur/tmp") ==
                HostDirectory(host: "mac d'arthur", path: "/tmp"))
    }

    @Test("Échappement en minuscules")
    func lowercaseHexEscape() {
        #expect(OSC7Parser.parse("file://srv/tmp/caf%c3%a9")?.path == "/tmp/café")
    }

    @Test("Un %2F est refusé : aucun composant POSIX ne contient de barre oblique")
    func encodedSlashRejected() {
        #expect(OSC7Parser.parse("file://srv/tmp/a%2Fb") == nil)
        #expect(OSC7Parser.parse("file://srv/tmp/a%2fb") == nil)
    }

    @Test("Séquence UTF-8 invalide")
    func invalidUTF8() {
        #expect(OSC7Parser.parse("file://srv/tmp/%FF%FE") == nil)
    }

    @Test("Échappements malformés")
    func malformedEscapes() {
        #expect(OSC7Parser.parse("file://srv/tmp/%zz") == nil)
        #expect(OSC7Parser.parse("file://srv/tmp/%A") == nil)
        #expect(OSC7Parser.parse("file://srv/tmp/%") == nil)
    }

    // MARK: - Terminateurs et préfixes

    @Test("Terminateur BEL")
    func bellTerminator() {
        #expect(OSC7Parser.parse("file://srv/tmp\u{07}") == HostDirectory(host: "srv", path: "/tmp"))
    }

    @Test("Terminateur ST (ESC backslash)")
    func stringTerminator() {
        #expect(OSC7Parser.parse("file://srv/tmp\u{1B}\\") == HostDirectory(host: "srv", path: "/tmp"))
    }

    @Test("Retour chariot et espaces de fin")
    func trailingWhitespace() {
        #expect(OSC7Parser.parse("file://srv/tmp \r\n") == HostDirectory(host: "srv", path: "/tmp"))
    }

    @Test("Charge utile incluant le code OSC")
    func withCommandPrefix() {
        #expect(OSC7Parser.parse("7;file://srv/tmp") == HostDirectory(host: "srv", path: "/tmp"))
    }

    // MARK: - Rejets

    @Test("Séquences tronquées", arguments: ["", "f", "fil", "file:", "file:/", "file://", "7;"])
    func truncated(_ payload: String) {
        #expect(OSC7Parser.parse(payload) == nil)
    }

    @Test("Autorité sans chemin")
    func authorityWithoutPath() {
        #expect(OSC7Parser.parse("file://srv") == nil)
    }

    @Test("Autre schéma")
    func otherScheme() {
        #expect(OSC7Parser.parse("http://srv/tmp") == nil)
        #expect(OSC7Parser.parse("/tmp") == nil)
    }

    @Test("Octet nul dans le chemin")
    func nulByte() {
        #expect(OSC7Parser.parse("file://srv/tmp/a%00b") == nil)
    }

    @Test("Un chemin relatif ne peut pas exister — l'autorité absorberait tout")
    func relativePath() {
        #expect(OSC7Parser.parse("file://tmp/../etc")?.path == "/../etc")
    }
}
