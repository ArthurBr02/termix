import Foundation
import Testing
@testable import Termix

@Suite("CrontabDocument")
struct CrontabDocumentTests {

    // MARK: - Corpus

    /// Un `/etc/crontab` Debian, à l'octet près.
    private let debianCrontab = """
    # /etc/crontab: system-wide crontab
    # Unlike any other crontab you don't have to run the `crontab'
    # command to install the new version when you edit this file
    # and files in /etc/cron.d. These files also have username fields,
    # that none of the other crontabs do.

    SHELL=/bin/sh
    PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin

    # Example of job definition:
    # .---------------- minute (0 - 59)
    # |  .------------- hour (0 - 23)
    # *  *  * * *  user-name command to be executed
    17 *\t* * *\troot    cd / && run-parts --report /etc/cron.hourly
    25 6\t* * *\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.daily; }
    47 6\t* * 7\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.weekly; }
    52 6\t1 * *\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.monthly; }
    #
    """

    private let certbotCronD = """
    # Upstream recommends attempting renewal twice a day
    0 */12 * * * root test -x /usr/bin/certbot -a \\! -d /run/systemd/system && perl -e 'sleep int(rand(43200))' && certbot -q renew

    """

    private let userCrontab = """
    MAILTO=arthur@example.net
    CRON_TZ=Europe/Paris

    # sauvegarde nocturne
    15 3 * * * /usr/local/bin/backup.sh --incremental
    @reboot /usr/local/bin/warmup.sh
    */5 * * * * curl -s https://example.net/ping > /dev/null 2>&1

    # désactivé le 3 août, à réactiver
    #0 4 * * 1 /usr/local/bin/rapport-hebdo.sh
    """

    private func document(_ text: String, dialect: CrontabDocument.Dialect) -> CrontabDocument {
        CrontabDocument.parse(Data(text.utf8), dialect: dialect)
    }

    // MARK: - Identité de round-trip

    @Test("Un /etc/crontab Debian se relit à l'octet près")
    func debianRoundTrip() {
        let data = Data(debianCrontab.utf8)
        #expect(CrontabDocument.parse(data, dialect: .system).rendered == data)
    }

    @Test("Un /etc/cron.d/certbot se relit à l'octet près")
    func cronDRoundTrip() {
        let data = Data(certbotCronD.utf8)
        #expect(CrontabDocument.parse(data, dialect: .system).rendered == data)
    }

    @Test("Une crontab utilisateur commentée se relit à l'octet près")
    func userRoundTrip() {
        let data = Data(userCrontab.utf8)
        #expect(CrontabDocument.parse(data, dialect: .user).rendered == data)
    }

    @Test("Un fichier vide, ou réduit à des sauts de ligne, se relit à l'identique")
    func degenerateRoundTrip() {
        for text in ["", "\n", "\n\n\n", "   \n\t\n"] {
            let data = Data(text.utf8)
            #expect(CrontabDocument.parse(data, dialect: .user).rendered == data)
        }
    }

    @Test("Un fichier en CRLF se relit à l'identique")
    func crlfRoundTrip() {
        let data = Data("MAILTO=a@b\r\n15 3 * * * /bin/true\r\n".utf8)
        let document = CrontabDocument.parse(data, dialect: .user)
        #expect(document.rendered == data)
        #expect(document.lineTerminator == "\r\n")
        // Le `\r` appartient au terminateur : il ne doit pas traîner au bout de la commande.
        guard case let .entry(entry) = document.rows[1].kind else {
            Issue.record("la deuxième ligne devrait être une entrée")
            return
        }
        #expect(entry.command == "/bin/true")
    }

    @Test("Un fichier sans fin de ligne finale se relit à l'identique")
    func missingTrailingNewline() {
        let data = Data("15 3 * * * /bin/true".utf8)
        let document = CrontabDocument.parse(data, dialect: .user)
        #expect(document.rendered == data)
        #expect(document.rows.count == 1)
    }

    // MARK: - Découpage

    @Test("Les lignes du /etc/crontab Debian sont classées correctement")
    func debianClassification() throws {
        let document = document(debianCrontab, dialect: .system)
        #expect(document.entries.count == 4)

        guard case let .environment(name, value) = document.rows[6].kind else {
            Issue.record("SHELL=/bin/sh devrait être une affectation")
            return
        }
        #expect(name == "SHELL")
        #expect(value == "/bin/sh")

        let first = try #require(document.entries.first)
        guard case let .entry(entry) = first.kind else { return }
        #expect(entry.schedule == "17 * * * *")
        #expect(entry.user == "root")
        #expect(entry.command == "cd / && run-parts --report /etc/cron.hourly")
    }

    @Test("Une crontab utilisateur n'a pas de champ utilisateur")
    func userDialect() throws {
        let document = document(userCrontab, dialect: .user)
        let entries = document.entries.compactMap { row -> CrontabDocument.Entry? in
            guard case let .entry(entry) = row.kind else { return nil }
            return entry
        }
        #expect(entries.count == 3)
        #expect(entries[0].schedule == "15 3 * * *")
        #expect(entries[0].user == nil)
        #expect(entries[0].command == "/usr/local/bin/backup.sh --incremental")
        #expect(entries[1].schedule == "@reboot")
        #expect(entries[1].command == "/usr/local/bin/warmup.sh")
        #expect(entries[2].command == "curl -s https://example.net/ping > /dev/null 2>&1")
    }

    @Test("CRON_TZ et MAILTO sont des affectations, pas des tâches")
    func assignments() {
        let document = document(userCrontab, dialect: .user)
        guard case let .environment(name, value) = document.rows[1].kind else {
            Issue.record("CRON_TZ devrait être une affectation")
            return
        }
        #expect(name == "CRON_TZ")
        #expect(value == "Europe/Paris")
    }

    @Test("Une tâche commentée reste un commentaire, jamais une tâche désactivée à demi")
    func commentedEntryStaysComment() {
        let document = document(userCrontab, dialect: .user)
        let commented = document.rows.last
        #expect(commented?.kind == .comment)
    }

    /// Une ligne incompréhensible reste affichée et éditable : c'est le fichier de quelqu'un
    /// d'autre, et le masquer cacherait ce qui tourne vraiment sur la machine.
    @Test("Une ligne illisible est signalée mais préservée")
    func unreadableLinePreserved() {
        let text = "15 3 * *\n15 3 * * * /bin/true\n"
        let data = Data(text.utf8)
        let document = CrontabDocument.parse(data, dialect: .user)
        #expect(document.rendered == data)
        guard case .unreadable = document.rows[0].kind else {
            Issue.record("la première ligne devrait être illisible")
            return
        }
        #expect(document.rows[0].text == "15 3 * *")
        #expect(document.entries.count == 1)
    }

    @Test("Un horaire syntaxiquement valide mais hors intervalle reste une entrée éditable")
    func outOfRangeScheduleIsStillAnEntry() throws {
        let document = document("99 3 * * * /bin/true", dialect: .user)
        let row = try #require(document.entries.first)
        guard case let .entry(entry) = row.kind else { return }
        #expect(entry.schedule == "99 3 * * *")
        // L'éditeur guidé se ferme, le texte brut reste : c'est `CronExpression` qui tranche.
        #expect(CronExpression.isValid(entry.schedule) == false)
    }

    @Test("Un « % » non échappé coupe la commande, et ça se dit")
    func unescapedPercent() throws {
        let text = "0 5 * * * mysql -e 'SELECT 1'%ligne d'entrée\n"
        let document = CrontabDocument.parse(Data(text.utf8), dialect: .user)
        #expect(document.rendered == Data(text.utf8))
        let row = try #require(document.entries.first)
        guard case let .entry(entry) = row.kind else { return }
        #expect(entry.hasUnescapedPercent)
        #expect(entry.executedCommand == "mysql -e 'SELECT 1'")
    }

    @Test("Un « % » échappé fait partie de la commande")
    func escapedPercent() throws {
        let document = document(#"0 5 * * * date +\%Y-\%m-\%d >> /var/log/dates"#, dialect: .user)
        let row = try #require(document.entries.first)
        guard case let .entry(entry) = row.kind else { return }
        #expect(entry.hasUnescapedPercent == false)
        #expect(entry.executedCommand == entry.command)
    }

    // MARK: - Patch

    @Test("Patcher une entrée au milieu ne touche à rien d'autre")
    func patchInTheMiddle() throws {
        let document = document(debianCrontab, dialect: .system)
        let target = try #require(document.entries.dropFirst().first)
        let patched = try #require(
            document.patched(target.id, with: "25 7\t* * *\troot\t/usr/local/bin/nuit.sh")
        )

        let before = debianCrontab.components(separatedBy: "\n")
        let after = String(decoding: patched, as: UTF8.self).components(separatedBy: "\n")
        #expect(before.count == after.count)
        let changed = zip(before, after).enumerated().filter { $0.element.0 != $0.element.1 }
        #expect(changed.count == 1)
        #expect(changed.first?.element.1 == "25 7\t* * *\troot\t/usr/local/bin/nuit.sh")
    }

    @Test("Le patch se relit et redonne une entrée cohérente")
    func patchReparses() throws {
        let document = document(userCrontab, dialect: .user)
        let target = try #require(document.entries.first)
        let patched = try #require(document.patched(target.id, with: "30 4 * * * /bin/true"))
        let reparsed = CrontabDocument.parse(patched, dialect: .user)
        guard case let .entry(entry) = try #require(reparsed.entries.first).kind else { return }
        #expect(entry.schedule == "30 4 * * *")
        #expect(entry.command == "/bin/true")
    }

    @Test("Ajouter une ligne rétablit le saut final manquant")
    func appendRestoresTrailingNewline() {
        let document = document("15 3 * * * /bin/true", dialect: .user)
        let appended = document.appending("0 4 * * * /bin/false")
        #expect(String(decoding: appended, as: UTF8.self) ==
                "15 3 * * * /bin/true\n0 4 * * * /bin/false\n")
    }

    @Test("Ajouter une ligne à un fichier CRLF conserve le CRLF")
    func appendKeepsCRLF() {
        let document = CrontabDocument.parse(Data("15 3 * * * /bin/true\r\n".utf8), dialect: .user)
        let appended = document.appending("0 4 * * * /bin/false")
        #expect(String(decoding: appended, as: UTF8.self) ==
                "15 3 * * * /bin/true\r\n0 4 * * * /bin/false\r\n")
    }

    @Test("Ajouter à un fichier vide n'ouvre pas le fichier par une ligne vide")
    func appendToEmptyFile() {
        let document = document("", dialect: .user)
        #expect(String(decoding: document.appending("0 4 * * * /bin/false"), as: UTF8.self) ==
                "0 4 * * * /bin/false\n")
    }

    @Test("Supprimer une ligne emporte son saut de ligne, pas celui du voisin")
    func removeLine() throws {
        let text = "# tête\n15 3 * * * /bin/true\n0 4 * * * /bin/false\n"
        let document = CrontabDocument.parse(Data(text.utf8), dialect: .user)
        let target = try #require(document.entries.first)
        let removed = try #require(document.removing(target.id))
        #expect(String(decoding: removed, as: UTF8.self) == "# tête\n0 4 * * * /bin/false\n")
    }

    @Test("Supprimer la dernière ligne ne laisse pas de ligne vide derrière")
    func removeLastLine() throws {
        let text = "# tête\n15 3 * * * /bin/true"
        let document = CrontabDocument.parse(Data(text.utf8), dialect: .user)
        let target = try #require(document.entries.first)
        let removed = try #require(document.removing(target.id))
        #expect(String(decoding: removed, as: UTF8.self) == "# tête")
    }

    @Test("Un identifiant de ligne inconnu ne produit rien plutôt qu'un fichier abîmé")
    func unknownRowID() {
        let document = document(userCrontab, dialect: .user)
        #expect(document.patched(999, with: "x") == nil)
        #expect(document.removing(999) == nil)
    }

    // MARK: - Condensé

    @Test("Le condensé change dès qu'un octet change")
    func hashDetectsChange() {
        let first = document("15 3 * * * /bin/true\n", dialect: .user)
        let second = document("15 3 * * * /bin/true \n", dialect: .user)
        #expect(first.sha256 != second.sha256)
        #expect(first.sha256 == document("15 3 * * * /bin/true\n", dialect: .user).sha256)
    }

    @Test("Le condensé est celui de sha256sum")
    func hashMatchesSha256sum() {
        // `printf 'termix\n' | sha256sum`
        let document = document("termix\n", dialect: .user)
        #expect(document.sha256 ==
                "6a774c24f86586de45b2a0de1f6f7f8dfecbc6601fc8b8f7cc6fd485391f48ab")
    }

    // MARK: - Rendu d'une entrée

    @Test("Une entrée se rend dans le dialecte du document")
    func renderEntry() {
        let entry = CrontabDocument.Entry(
            schedule: "0 4 * * *", user: "www-data", command: "/bin/false"
        )
        #expect(document("", dialect: .user).line(for: entry) == "0 4 * * * /bin/false")
        #expect(document("", dialect: .system).line(for: entry) ==
                "0 4 * * * www-data /bin/false")
    }
}
