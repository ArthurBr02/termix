import Testing
@testable import Termix

@Suite("TypedLine")
struct TypedLineTests {

    private func typed(_ text: String, into line: inout TypedLine) -> [String] {
        line.consume(Array(text.utf8))
    }

    @Test("Une ligne validée est rendue, et le tampon repart vide")
    func completedLine() {
        var line = TypedLine()
        #expect(typed("rm -rf /var/log", into: &line).isEmpty)
        #expect(line.text == "rm -rf /var/log")
        #expect(typed("\r", into: &line) == ["rm -rf /var/log"])
        #expect(line.isEmpty)
    }

    @Test("Le saut de ligne vaut validation, comme le retour chariot")
    func newlineAlsoValidates() {
        var line = TypedLine()
        #expect(typed("uptime\n", into: &line) == ["uptime"])
    }

    @Test("Un collage de plusieurs lignes les rend toutes")
    func pastedBlock() {
        var line = TypedLine()
        #expect(typed("cd /tmp\nrm -rf cache\n", into: &line) == ["cd /tmp", "rm -rf cache"])
    }

    @Test("Un collage se terminant sans retour laisse la dernière ligne en cours")
    func pastedBlockWithoutTrailingNewline() {
        var line = TypedLine()
        #expect(typed("cd /tmp\nrm -rf", into: &line) == ["cd /tmp"])
        #expect(line.text == "rm -rf")
    }

    @Test("Retour arrière")
    func backspace() {
        var line = TypedLine()
        _ = typed("rmm", into: &line)
        _ = line.consume([0x7f])
        #expect(line.text == "rm")
    }

    @Test("Un retour arrière efface un caractère, pas un octet")
    func backspaceOnMultibyte() {
        var line = TypedLine()
        _ = typed("café", into: &line)
        _ = line.consume([0x7f])
        #expect(line.text == "caf")
    }

    @Test("Ctrl-U et Ctrl-C vident la ligne")
    func killLine() {
        var line = TypedLine()
        _ = typed("rm -rf /", into: &line)
        _ = line.consume([0x15])
        #expect(line.isEmpty)

        _ = typed("rm -rf /", into: &line)
        _ = line.consume([0x03])
        #expect(line.isEmpty)
    }

    /// Une flèche ou un rappel d'historique modifient l'écran sans passer par nous : prétendre
    /// connaître la ligne à ce moment-là ferait contrôler une commande qui n'est pas celle qui
    /// partira.
    @Test("Une séquence d'échappement vide le tampon sans laisser ses octets")
    func escapeSequenceClears() {
        var line = TypedLine()
        _ = typed("rm -rf", into: &line)
        _ = line.consume([0x1b, 0x5b, 0x41])
        #expect(line.isEmpty)

        _ = typed("ls", into: &line)
        #expect(line.text == "ls")
    }

    @Test("Une séquence SS3 — touche de fonction — ne laisse pas non plus de résidu")
    func functionKeySequence() {
        var line = TypedLine()
        _ = line.consume([0x1b, 0x4f, 0x50])
        _ = typed("date", into: &line)
        #expect(line.text == "date")
    }

    @Test("La touche Entrée après une flèche ne rend qu'une ligne vide")
    func enterAfterHistoryRecall() {
        var line = TypedLine()
        _ = line.consume([0x1b, 0x5b, 0x41])
        #expect(line.consume([0x0d]) == [""])
    }

    @Test("Les autres caractères de contrôle n'entrent pas dans le texte")
    func controlCharactersIgnored() {
        var line = TypedLine()
        _ = typed("ls", into: &line)
        _ = line.consume([0x09, 0x0c])
        _ = typed("-l", into: &line)
        #expect(line.text == "ls-l")
    }

    @Test("Accents et emoji traversent intacts")
    func unicodeRoundTrip() {
        var line = TypedLine()
        #expect(typed("echo « café ☕ »\r", into: &line) == ["echo « café ☕ »"])
    }
}
