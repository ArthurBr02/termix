#include "cron/CrontabDocument.hpp"

#include "cron/CronExpression.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using termix::CronExpression;
using termix::CrontabDocument;

namespace {

std::vector<uint8_t> bytesOf(const std::string& text) { return std::vector<uint8_t>(text.begin(), text.end()); }

std::string stringOf(const std::vector<uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

CrontabDocument document(const std::string& text, CrontabDocument::Dialect dialect) {
    return CrontabDocument::parse(bytesOf(text), dialect);
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (true) {
        const size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start));
        start = newline + 1;
    }
    return lines;
}

// MARK: - Corpus

/// Un `/etc/crontab` Debian, à l'octet près.
const std::string debianCrontab =
    "# /etc/crontab: system-wide crontab\n"
    "# Unlike any other crontab you don't have to run the `crontab'\n"
    "# command to install the new version when you edit this file\n"
    "# and files in /etc/cron.d. These files also have username fields,\n"
    "# that none of the other crontabs do.\n"
    "\n"
    "SHELL=/bin/sh\n"
    "PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin\n"
    "\n"
    "# Example of job definition:\n"
    "# .---------------- minute (0 - 59)\n"
    "# |  .------------- hour (0 - 23)\n"
    "# *  *  * * *  user-name command to be executed\n"
    "17 *\t* * *\troot    cd / && run-parts --report /etc/cron.hourly\n"
    "25 6\t* * *\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.daily; }\n"
    "47 6\t* * 7\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.weekly; }\n"
    "52 6\t1 * *\troot\ttest -x /usr/sbin/anacron || { cd / && run-parts --report /etc/cron.monthly; }\n"
    "#";

const std::string certbotCronD =
    "# Upstream recommends attempting renewal twice a day\n"
    "0 */12 * * * root test -x /usr/bin/certbot -a \\! -d /run/systemd/system && "
    "perl -e 'sleep int(rand(43200))' && certbot -q renew\n";

const std::string userCrontab =
    "MAILTO=arthur@example.net\n"
    "CRON_TZ=Europe/Paris\n"
    "\n"
    "# sauvegarde nocturne\n"
    "15 3 * * * /usr/local/bin/backup.sh --incremental\n"
    "@reboot /usr/local/bin/warmup.sh\n"
    "*/5 * * * * curl -s https://example.net/ping > /dev/null 2>&1\n"
    "\n"
    "# désactivé le 3 août, à réactiver\n"
    "#0 4 * * 1 /usr/local/bin/rapport-hebdo.sh";

}  // namespace

// MARK: - Identité de round-trip

TEST_CASE("Un /etc/crontab Debian se relit à l'octet près", "[CrontabDocument]") {
    const auto data = bytesOf(debianCrontab);
    REQUIRE(CrontabDocument::parse(data, CrontabDocument::Dialect::system).rendered() == data);
}

TEST_CASE("Un /etc/cron.d/certbot se relit à l'octet près", "[CrontabDocument]") {
    const auto data = bytesOf(certbotCronD);
    REQUIRE(CrontabDocument::parse(data, CrontabDocument::Dialect::system).rendered() == data);
}

TEST_CASE("Une crontab utilisateur commentée se relit à l'octet près", "[CrontabDocument]") {
    const auto data = bytesOf(userCrontab);
    REQUIRE(CrontabDocument::parse(data, CrontabDocument::Dialect::user).rendered() == data);
}

TEST_CASE("Un fichier vide, ou réduit à des sauts de ligne, se relit à l'identique", "[CrontabDocument]") {
    for (const std::string& text : {std::string(""), std::string("\n"), std::string("\n\n\n"),
                                     std::string("   \n\t\n")}) {
        const auto data = bytesOf(text);
        REQUIRE(CrontabDocument::parse(data, CrontabDocument::Dialect::user).rendered() == data);
    }
}

TEST_CASE("Un fichier en CRLF se relit à l'identique", "[CrontabDocument]") {
    const auto data = bytesOf("MAILTO=a@b\r\n15 3 * * * /bin/true\r\n");
    const auto doc = CrontabDocument::parse(data, CrontabDocument::Dialect::user);
    REQUIRE(doc.rendered() == data);
    REQUIRE(doc.lineTerminator() == "\r\n");
    // Le `\r` appartient au terminateur : il ne doit pas traîner au bout de la commande.
    REQUIRE(std::holds_alternative<CrontabDocument::Entry>(doc.rows()[1].kind));
    REQUIRE(std::get<CrontabDocument::Entry>(doc.rows()[1].kind).command == "/bin/true");
}

TEST_CASE("Un fichier sans fin de ligne finale se relit à l'identique", "[CrontabDocument]") {
    const auto data = bytesOf("15 3 * * * /bin/true");
    const auto doc = CrontabDocument::parse(data, CrontabDocument::Dialect::user);
    REQUIRE(doc.rendered() == data);
    REQUIRE(doc.rows().size() == 1);
}

// MARK: - Découpage

TEST_CASE("Les lignes du /etc/crontab Debian sont classées correctement", "[CrontabDocument]") {
    const auto doc = document(debianCrontab, CrontabDocument::Dialect::system);
    REQUIRE(doc.entries().size() == 4);

    REQUIRE(std::holds_alternative<CrontabDocument::Environment>(doc.rows()[6].kind));
    const auto& shell = std::get<CrontabDocument::Environment>(doc.rows()[6].kind);
    REQUIRE(shell.name == "SHELL");
    REQUIRE(shell.value == "/bin/sh");

    const auto first = doc.entries().front();
    const auto& entry = std::get<CrontabDocument::Entry>(first.kind);
    REQUIRE(entry.schedule == "17 * * * *");
    REQUIRE(entry.user == "root");
    REQUIRE(entry.command == "cd / && run-parts --report /etc/cron.hourly");
}

TEST_CASE("Une crontab utilisateur n'a pas de champ utilisateur", "[CrontabDocument]") {
    const auto doc = document(userCrontab, CrontabDocument::Dialect::user);
    std::vector<CrontabDocument::Entry> entries;
    for (const auto& row : doc.entries()) entries.push_back(std::get<CrontabDocument::Entry>(row.kind));

    REQUIRE(entries.size() == 3);
    REQUIRE(entries[0].schedule == "15 3 * * *");
    REQUIRE_FALSE(entries[0].user.has_value());
    REQUIRE(entries[0].command == "/usr/local/bin/backup.sh --incremental");
    REQUIRE(entries[1].schedule == "@reboot");
    REQUIRE(entries[1].command == "/usr/local/bin/warmup.sh");
    REQUIRE(entries[2].command == "curl -s https://example.net/ping > /dev/null 2>&1");
}

TEST_CASE("CRON_TZ et MAILTO sont des affectations, pas des tâches", "[CrontabDocument]") {
    const auto doc = document(userCrontab, CrontabDocument::Dialect::user);
    REQUIRE(std::holds_alternative<CrontabDocument::Environment>(doc.rows()[1].kind));
    const auto& tz = std::get<CrontabDocument::Environment>(doc.rows()[1].kind);
    REQUIRE(tz.name == "CRON_TZ");
    REQUIRE(tz.value == "Europe/Paris");
}

TEST_CASE("Une tâche commentée reste un commentaire, jamais une tâche désactivée à demi", "[CrontabDocument]") {
    const auto doc = document(userCrontab, CrontabDocument::Dialect::user);
    REQUIRE(std::holds_alternative<CrontabDocument::Comment>(doc.rows().back().kind));
}

/// Une ligne incompréhensible reste affichée et éditable : c'est le fichier de quelqu'un
/// d'autre, et le masquer cacherait ce qui tourne vraiment sur la machine.
TEST_CASE("Une ligne illisible est signalée mais préservée", "[CrontabDocument]") {
    const auto data = bytesOf("15 3 * *\n15 3 * * * /bin/true\n");
    const auto doc = CrontabDocument::parse(data, CrontabDocument::Dialect::user);
    REQUIRE(doc.rendered() == data);
    REQUIRE(std::holds_alternative<CrontabDocument::Unreadable>(doc.rows()[0].kind));
    REQUIRE(doc.rows()[0].text == "15 3 * *");
    REQUIRE(doc.entries().size() == 1);
}

TEST_CASE("Un horaire syntaxiquement valide mais hors intervalle reste une entrée éditable", "[CrontabDocument]") {
    const auto doc = document("99 3 * * * /bin/true", CrontabDocument::Dialect::user);
    const auto row = doc.entries().front();
    const auto& entry = std::get<CrontabDocument::Entry>(row.kind);
    REQUIRE(entry.schedule == "99 3 * * *");
    // L'éditeur guidé se ferme, le texte brut reste : c'est `CronExpression` qui tranche.
    REQUIRE_FALSE(CronExpression::isValid(entry.schedule));
}

TEST_CASE("Un « % » non échappé coupe la commande, et ça se dit", "[CrontabDocument]") {
    const std::string text = "0 5 * * * mysql -e 'SELECT 1'%ligne d'entrée\n";
    const auto doc = CrontabDocument::parse(bytesOf(text), CrontabDocument::Dialect::user);
    REQUIRE(doc.rendered() == bytesOf(text));
    const auto row = doc.entries().front();
    const auto& entry = std::get<CrontabDocument::Entry>(row.kind);
    REQUIRE(entry.hasUnescapedPercent());
    REQUIRE(entry.executedCommand() == "mysql -e 'SELECT 1'");
}

TEST_CASE("Un « % » échappé fait partie de la commande", "[CrontabDocument]") {
    const auto doc = document(
        R"(0 5 * * * date +\%Y-\%m-\%d >> /var/log/dates)", CrontabDocument::Dialect::user
    );
    const auto row = doc.entries().front();
    const auto& entry = std::get<CrontabDocument::Entry>(row.kind);
    REQUIRE_FALSE(entry.hasUnescapedPercent());
    REQUIRE(entry.executedCommand() == entry.command);
}

// MARK: - Patch

TEST_CASE("Patcher une entrée au milieu ne touche à rien d'autre", "[CrontabDocument]") {
    const auto doc = document(debianCrontab, CrontabDocument::Dialect::system);
    const auto target = doc.entries()[1];
    const auto patched = doc.patched(target.id, "25 7\t* * *\troot\t/usr/local/bin/nuit.sh");
    REQUIRE(patched.has_value());

    const auto before = splitLines(debianCrontab);
    const auto after = splitLines(stringOf(*patched));
    REQUIRE(before.size() == after.size());

    size_t changedCount = 0;
    std::string changedLine;
    for (size_t i = 0; i < before.size(); ++i) {
        if (before[i] != after[i]) {
            ++changedCount;
            changedLine = after[i];
        }
    }
    REQUIRE(changedCount == 1);
    REQUIRE(changedLine == "25 7\t* * *\troot\t/usr/local/bin/nuit.sh");
}

TEST_CASE("Le patch se relit et redonne une entrée cohérente", "[CrontabDocument]") {
    const auto doc = document(userCrontab, CrontabDocument::Dialect::user);
    const auto target = doc.entries().front();
    const auto patched = doc.patched(target.id, "30 4 * * * /bin/true");
    REQUIRE(patched.has_value());
    const auto reparsed = CrontabDocument::parse(*patched, CrontabDocument::Dialect::user);
    const auto row = reparsed.entries().front();
    const auto& entry = std::get<CrontabDocument::Entry>(row.kind);
    REQUIRE(entry.schedule == "30 4 * * *");
    REQUIRE(entry.command == "/bin/true");
}

TEST_CASE("Ajouter une ligne rétablit le saut final manquant", "[CrontabDocument]") {
    const auto doc = document("15 3 * * * /bin/true", CrontabDocument::Dialect::user);
    const auto appended = doc.appending("0 4 * * * /bin/false");
    REQUIRE(stringOf(appended) == "15 3 * * * /bin/true\n0 4 * * * /bin/false\n");
}

TEST_CASE("Ajouter une ligne à un fichier CRLF conserve le CRLF", "[CrontabDocument]") {
    const auto doc = CrontabDocument::parse(bytesOf("15 3 * * * /bin/true\r\n"), CrontabDocument::Dialect::user);
    const auto appended = doc.appending("0 4 * * * /bin/false");
    REQUIRE(stringOf(appended) == "15 3 * * * /bin/true\r\n0 4 * * * /bin/false\r\n");
}

TEST_CASE("Ajouter à un fichier vide n'ouvre pas le fichier par une ligne vide", "[CrontabDocument]") {
    const auto doc = document("", CrontabDocument::Dialect::user);
    REQUIRE(stringOf(doc.appending("0 4 * * * /bin/false")) == "0 4 * * * /bin/false\n");
}

TEST_CASE("Supprimer une ligne emporte son saut de ligne, pas celui du voisin", "[CrontabDocument]") {
    const std::string text = "# tête\n15 3 * * * /bin/true\n0 4 * * * /bin/false\n";
    const auto doc = CrontabDocument::parse(bytesOf(text), CrontabDocument::Dialect::user);
    const auto target = doc.entries().front();
    const auto removed = doc.removing(target.id);
    REQUIRE(removed.has_value());
    REQUIRE(stringOf(*removed) == "# tête\n0 4 * * * /bin/false\n");
}

TEST_CASE("Supprimer la dernière ligne ne laisse pas de ligne vide derrière", "[CrontabDocument]") {
    const std::string text = "# tête\n15 3 * * * /bin/true";
    const auto doc = CrontabDocument::parse(bytesOf(text), CrontabDocument::Dialect::user);
    const auto target = doc.entries().front();
    const auto removed = doc.removing(target.id);
    REQUIRE(removed.has_value());
    REQUIRE(stringOf(*removed) == "# tête");
}

TEST_CASE("Un identifiant de ligne inconnu ne produit rien plutôt qu'un fichier abîmé", "[CrontabDocument]") {
    const auto doc = document(userCrontab, CrontabDocument::Dialect::user);
    REQUIRE_FALSE(doc.patched(999, "x").has_value());
    REQUIRE_FALSE(doc.removing(999).has_value());
}

// MARK: - Condensé

TEST_CASE("Le condensé change dès qu'un octet change", "[CrontabDocument]") {
    const auto first = document("15 3 * * * /bin/true\n", CrontabDocument::Dialect::user);
    const auto second = document("15 3 * * * /bin/true \n", CrontabDocument::Dialect::user);
    REQUIRE(first.sha256() != second.sha256());
    REQUIRE(first.sha256() == document("15 3 * * * /bin/true\n", CrontabDocument::Dialect::user).sha256());
}

TEST_CASE("Le condensé est celui de sha256sum", "[CrontabDocument]") {
    // `printf 'termix\n' | sha256sum`
    const auto doc = document("termix\n", CrontabDocument::Dialect::user);
    REQUIRE(doc.sha256() == "6a774c24f86586de45b2a0de1f6f7f8dfecbc6601fc8b8f7cc6fd485391f48ab");
}

// MARK: - Rendu d'une entrée

TEST_CASE("Une entrée se rend dans le dialecte du document", "[CrontabDocument]") {
    const CrontabDocument::Entry entry{"0 4 * * *", std::string("www-data"), "/bin/false"};
    REQUIRE(document("", CrontabDocument::Dialect::user).line(entry) == "0 4 * * * /bin/false");
    REQUIRE(document("", CrontabDocument::Dialect::system).line(entry) == "0 4 * * * www-data /bin/false");
}
