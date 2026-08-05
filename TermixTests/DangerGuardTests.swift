import Testing
@testable import Termix

@Suite("DangerGuard")
struct DangerGuardTests {
    private let guard_ = DangerGuard()

    private func rule(_ line: String) -> String? {
        guard_.evaluate(line)?.rule.key
    }

    // MARK: - Ce qui doit déclencher

    @Test("Suppression récursive, dans ses formes courantes", arguments: [
        "rm -rf /var/log",
        "sudo rm -rf /",
        "rm -fr .",
        "rm -r -f build",
        "rm -Rf dossier",
        "rm --recursive --force /srv/data",
        "rm -vrf *",
        "cd /tmp && rm -rf cache",
    ])
    func recursiveRemoval(_ line: String) {
        #expect(rule(line) == "rm-recursive-force")
    }

    @Test("Écriture directe sur un périphérique", arguments: [
        "dd if=image.iso of=/dev/sda bs=4M",
        "sudo dd of=/dev/disk2 if=/tmp/x",
    ])
    func rawDeviceWrite(_ line: String) {
        #expect(rule(line) == "dd-to-device")
    }

    @Test("Redirection vers un disque", arguments: [
        "cat image.iso > /dev/sda",
        "gunzip -c img.gz >/dev/nvme0n1",
    ])
    func redirectToDisk(_ line: String) {
        #expect(rule(line) == "redirect-to-disk")
    }

    @Test("Formatage", arguments: ["mkfs.ext4 /dev/sdb1", "sudo mkfs -t xfs /dev/vdb", "newfs /dev/disk3"])
    func format(_ line: String) {
        #expect(rule(line) == "mkfs")
    }

    @Test("Arrêt de service", arguments: [
        "systemctl stop nginx",
        "sudo systemctl disable --now postgresql",
        "service apache2 stop",
    ])
    func serviceStop(_ line: String) {
        #expect(rule(line) == "systemctl-stop")
    }

    @Test("SQL destructeur", arguments: [
        "psql -c \"DROP TABLE users\"",
        "mysql -e 'drop database prod'",
        "TRUNCATE TABLE commandes;",
    ])
    func destructiveSQL(_ line: String) {
        #expect(rule(line) == "sql-drop")
    }

    @Test("Arrêt de la machine", arguments: ["sudo reboot", "shutdown -h now", "poweroff"])
    func power(_ line: String) {
        #expect(rule(line) == "power")
    }

    @Test("Droits récursifs à la racine")
    func recursiveChmodAtRoot() {
        #expect(rule("chmod -R 777 /") == "chown-chmod-recursive-root")
        #expect(rule("sudo chown -R www-data /") == "chown-chmod-recursive-root")
    }

    // MARK: - Faux positifs

    /// Une confirmation qui apparaît pour rien devient un réflexe qu'on valide sans lire ; c'est
    /// exactement ce qui la rend inutile le jour où elle compte.
    @Test("Commandes anodines proches des motifs", arguments: [
        "rm vieux.log",
        "rm -i brouillon.txt",
        "git rm --cached secrets.env",
        "ls -lrt /var/log",
        "grep -rn drop table.sql",
        "systemctl status nginx",
        "systemctl restart nginx",
        "sudo systemctl start postgresql",
        "cat fichier > /dev/null",
        "ls /dev/sda",
        "ddrescue if=/dev/sda of=/tmp/image.img",
        "mkfsck --help",
        "cd ~/Dropbox && ls",
        "echo 'backdrop table' >> notes.txt",
        "chmod -R 755 /var/www",
        "chown -R arthur:staff ~/Projets",
        "brew install coreutils",
        "tail -f /var/log/syslog",
    ])
    func falsePositives(_ line: String) {
        #expect(guard_.evaluate(line) == nil, "« \(line) » ne devrait rien déclencher")
    }

    @Test("Ligne vide ou blanche")
    func blank() {
        #expect(guard_.evaluate("") == nil)
        #expect(guard_.evaluate("   \n") == nil)
    }

    // MARK: - Règles

    @Test("Le texte déclencheur est rendu, pour que l'utilisateur puisse en juger")
    func matchedTextIsReported() {
        let match = guard_.evaluate("sudo rm -rf /var/lib/mysql")
        #expect(match?.matched == "rm")
        #expect(match?.rule.name == "Suppression récursive forcée")
    }

    @Test("Une règle désactivée ne déclenche pas")
    func disabledRule() {
        var rules = DangerRule.builtIn
        for index in rules.indices { rules[index].isEnabled = false }
        #expect(DangerGuard(rules: rules).evaluate("rm -rf /") == nil)
    }

    @Test("Un motif illisible est ignoré, les autres continuent de protéger")
    func brokenPatternIsSkipped() {
        let broken = DangerRule(name: "cassée", pattern: "rm (-rf")
        let guarded = DangerGuard(rules: [broken] + DangerRule.builtIn)
        #expect(guarded.evaluate("rm -rf /")?.rule.key == "rm-recursive-force")
    }

    @Test("Tous les motifs livrés compilent")
    func builtInPatternsCompile() throws {
        for rule in DangerRule.builtIn {
            try DangerGuard.validate(pattern: rule.pattern)
        }
    }

    @Test("Un motif fautif saisi par l'utilisateur est refusé à l'enregistrement")
    func invalidPatternRejected() {
        #expect(throws: (any Error).self) { try DangerGuard.validate(pattern: "rm (-rf") }
    }

    @Test("Une règle de l'utilisateur s'ajoute et déclenche")
    func customRule() {
        let custom = DangerRule(name: "Déploiement", pattern: #"\bdeploy\s+--prod\b"#)
        let guarded = DangerGuard(rules: DangerRule.builtIn + [custom])
        #expect(guarded.evaluate("./deploy --prod")?.rule.name == "Déploiement")
    }
}
