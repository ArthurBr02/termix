#include "terminal/DangerGuard.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <optional>
#include <string>

using namespace termix;

namespace {

std::optional<std::string> ruleKey(const DangerGuard& guard, const std::string& line) {
    const auto match = guard.evaluate(line);
    if (!match) return std::nullopt;
    return match->rule.key;
}

}  // namespace

// MARK: - Ce qui doit déclencher

TEST_CASE("Suppression récursive, dans ses formes courantes", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "rm -rf /var/log", "sudo rm -rf /", "rm -fr .", "rm -r -f build", "rm -Rf dossier",
        "rm --recursive --force /srv/data", "rm -vrf *", "cd /tmp && rm -rf cache");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "rm-recursive-force");
}

TEST_CASE("Écriture directe sur un périphérique", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "dd if=image.iso of=/dev/sda bs=4M", "sudo dd of=/dev/disk2 if=/tmp/x");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "dd-to-device");
}

TEST_CASE("Redirection vers un disque", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{}, "cat image.iso > /dev/sda", "gunzip -c img.gz >/dev/nvme0n1");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "redirect-to-disk");
}

TEST_CASE("Formatage", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{}, "mkfs.ext4 /dev/sdb1", "sudo mkfs -t xfs /dev/vdb", "newfs /dev/disk3");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "mkfs");
}

TEST_CASE("Effacement d'un disque", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "diskutil eraseDisk JHFS+ backup disk2", "diskutil zerodisk disk3", "diskutil reformat disk4",
        "DISKUTIL PARTITIONDISK disk5");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "diskutil-erase");
}

TEST_CASE("Arrêt de service", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "systemctl stop nginx", "sudo systemctl disable --now postgresql", "service apache2 stop");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "systemctl-stop");
}

TEST_CASE("SQL destructeur", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "psql -c \"DROP TABLE users\"", "mysql -e 'drop database prod'", "TRUNCATE TABLE commandes;");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "sql-drop");
}

TEST_CASE("Arrêt de la machine", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{}, "sudo reboot", "shutdown -h now", "poweroff");
    CAPTURE(line);
    REQUIRE(ruleKey(guard, line) == "power");
}

TEST_CASE("Droits récursifs à la racine", "[DangerGuard]") {
    DangerGuard guard;
    REQUIRE(ruleKey(guard, "chmod -R 777 /") == "chown-chmod-recursive-root");
    REQUIRE(ruleKey(guard, "sudo chown -R www-data /") == "chown-chmod-recursive-root");
}

// MARK: - Faux positifs

/// Une confirmation qui apparaît pour rien devient un réflexe qu'on valide sans lire ; c'est
/// exactement ce qui la rend inutile le jour où elle compte.
TEST_CASE("Commandes anodines proches des motifs", "[DangerGuard]") {
    DangerGuard guard;
    const auto line = GENERATE(as<std::string>{},
        "rm vieux.log", "rm -i brouillon.txt", "git rm --cached secrets.env", "ls -lrt /var/log",
        "grep -rn drop table.sql", "systemctl status nginx", "systemctl restart nginx",
        "sudo systemctl start postgresql", "cat fichier > /dev/null", "ls /dev/sda",
        "ddrescue if=/dev/sda of=/tmp/image.img", "mkfsck --help", "cd ~/Dropbox && ls",
        "echo 'backdrop table' >> notes.txt", "chmod -R 755 /var/www", "chown -R arthur:staff ~/Projets",
        "brew install coreutils", "tail -f /var/log/syslog");
    CAPTURE(line);
    INFO("« " << line << " » ne devrait rien déclencher");
    REQUIRE_FALSE(guard.evaluate(line).has_value());
}

TEST_CASE("Ligne vide ou blanche", "[DangerGuard]") {
    DangerGuard guard;
    REQUIRE_FALSE(guard.evaluate("").has_value());
    REQUIRE_FALSE(guard.evaluate("   \n").has_value());
}

// MARK: - Règles

TEST_CASE("Le texte déclencheur est rendu, pour que l'utilisateur puisse en juger", "[DangerGuard]") {
    DangerGuard guard;
    const auto match = guard.evaluate("sudo rm -rf /var/lib/mysql");
    REQUIRE(match.has_value());
    REQUIRE(match->matched == "rm");
    REQUIRE(match->rule.name == "Suppression récursive forcée");
}

TEST_CASE("Une règle désactivée ne déclenche pas", "[DangerGuard]") {
    auto rules = DangerRule::builtIn();
    for (auto& rule : rules) rule.isEnabled = false;
    REQUIRE_FALSE(DangerGuard(rules).evaluate("rm -rf /").has_value());
}

TEST_CASE("Un motif illisible est ignoré, les autres continuent de protéger", "[DangerGuard]") {
    DangerRule broken{.id = Uuid::random(), .key = std::nullopt, .name = "cassée", .pattern = "rm (-rf"};
    std::vector<DangerRule> rules{broken};
    const auto& builtIn = DangerRule::builtIn();
    rules.insert(rules.end(), builtIn.begin(), builtIn.end());

    DangerGuard guard(rules);
    const auto match = guard.evaluate("rm -rf /");
    REQUIRE(match.has_value());
    REQUIRE(match->rule.key == "rm-recursive-force");
}

TEST_CASE("Tous les motifs livrés compilent", "[DangerGuard]") {
    for (const auto& rule : DangerRule::builtIn()) {
        REQUIRE(DangerGuard::validate(rule.pattern));
    }
}

TEST_CASE("Un motif fautif saisi par l'utilisateur est refusé à l'enregistrement", "[DangerGuard]") {
    REQUIRE_FALSE(DangerGuard::validate("rm (-rf"));
}

TEST_CASE("Une règle de l'utilisateur s'ajoute et déclenche", "[DangerGuard]") {
    DangerRule custom{.id = Uuid::random(), .key = std::nullopt, .name = "Déploiement", .pattern = R"(\bdeploy\s+--prod\b)"};
    auto rules = DangerRule::builtIn();
    rules.push_back(custom);

    DangerGuard guard(rules);
    const auto match = guard.evaluate("./deploy --prod");
    REQUIRE(match.has_value());
    REQUIRE(match->rule.name == "Déploiement");
}
