#include "terminal/DangerGuard.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <regex>
#include <string_view>

namespace termix {
namespace {

constexpr std::string_view kWhitespace = " \t\n\r\f\v";

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(kWhitespace);
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(kWhitespace);
    return text.substr(first, last - first + 1);
}

/// `NSRegularExpression` accepte les drapeaux en ligne ; `std::regex` en grammaire ECMAScript ne
/// connaît que `std::regex::icase` à la construction. Les motifs sont stockés tels quels dans
/// `preferences.json`, un fichier partagé avec l'implémentation Swift — il est exclu de les
/// réécrire. On reconnaît donc le seul préfixe que les règles livrées emploient et on le convertit.
std::optional<std::regex> compile(const std::string& pattern) {
    constexpr std::string_view caseInsensitivePrefix = "(?i)";
    auto flags = std::regex::ECMAScript;
    std::string body = pattern;

    if (body.starts_with(caseInsensitivePrefix)) {
        flags |= std::regex::icase;
        body = body.substr(caseInsensitivePrefix.size());
    }

    try {
        return std::regex(body, flags);
    } catch (const std::regex_error&) {
        return std::nullopt;
    }
}

}  // namespace

const std::vector<DangerRule>& DangerRule::builtIn() {
    static const std::vector<DangerRule> rules = {
        DangerRule{
            .id = Uuid::random(),
            .key = "rm-recursive-force",
            .name = "Suppression récursive forcée",
            // Deux prédictions indépendantes sur la même suite de drapeaux : `-rf`, `-fr`, `-r -f`
            // et `--recursive --force` tombent tous dedans, dans n'importe quel ordre.
            .pattern = R"(\brm\b(?=(\s+-\S+)*\s+(-[a-zA-Z]*[rR]|--recursive))(?=(\s+-\S+)*\s+(-[a-zA-Z]*f|--force)))",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "dd-to-device",
            .name = "Écriture directe sur un périphérique",
            .pattern = R"(\bdd\b[^;|&]*\bof=/dev/)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "redirect-to-disk",
            .name = "Redirection vers un disque",
            .pattern = R"(>\s*/dev/(sd|hd|vd|nvme|disk|rdisk))",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "mkfs",
            .name = "Formatage d'un système de fichiers",
            .pattern = R"(\b(mkfs(\.[a-z0-9]+)?|mke2fs|newfs)\b)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "diskutil-erase",
            .name = "Effacement d'un disque",
            .pattern = R"((?i)\bdiskutil\s+(erase\w*|zerodisk|reformat|partitiondisk)\b)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "systemctl-stop",
            .name = "Arrêt ou désactivation d'un service",
            .pattern = R"(\b(systemctl\b[^;|&]*\b(stop|disable|mask)|service\s+\S+\s+stop)\b)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "sql-drop",
            .name = "Suppression d'objet SQL",
            // L'objet visé est exigé : sans lui, `grep -rn drop table.sql` déclencherait la
            // confirmation, et une instruction SQL sans nom de table n'existe de toute façon pas.
            .pattern = R"((?i)\b(drop|truncate)\s+(table|database|schema)\s+\S)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "power",
            .name = "Arrêt ou redémarrage de la machine",
            .pattern = R"(\b(reboot|poweroff|halt|shutdown|init\s+0)\b)",
        },
        DangerRule{
            .id = Uuid::random(),
            .key = "chown-chmod-recursive-root",
            .name = "Changement de droits récursif à la racine",
            .pattern = R"(\b(chmod|chown)\b(\s+-\S+)*\s+-[a-zA-Z]*R[a-zA-Z]*\b[^;|&]*\s/(\s|$))",
        },
    };
    return rules;
}

void to_json(nlohmann::json& json, const DangerRule& rule) {
    json = nlohmann::json{
        {"id", rule.id},
        {"name", rule.name},
        {"pattern", rule.pattern},
        {"isEnabled", rule.isEnabled},
    };
    // Comme `encodeIfPresent` côté Swift : une clé absente pour une règle de l'utilisateur, pas une
    // valeur `null` — c'est ainsi que macOS écrit ses propres fichiers.
    if (rule.key) json["key"] = *rule.key;
}

void from_json(const nlohmann::json& json, DangerRule& rule) {
    rule.id = json.at("id").get<Uuid>();
    rule.name = json.at("name").get<std::string>();
    rule.pattern = json.at("pattern").get<std::string>();
    rule.isEnabled = json.at("isEnabled").get<bool>();
    if (json.contains("key") && !json.at("key").is_null()) {
        rule.key = json.at("key").get<std::string>();
    } else {
        rule.key = std::nullopt;
    }
}

std::optional<DangerGuard::Match> DangerGuard::evaluate(const std::string& line) const {
    const auto command = trimmed(line);
    if (command.empty()) return std::nullopt;

    for (const auto& rule : rules_) {
        if (!rule.isEnabled) continue;
        const auto regex = compile(rule.pattern);
        if (!regex) continue;

        std::smatch match;
        if (!std::regex_search(command, match, *regex)) continue;
        return Match{rule, match.str(0)};
    }
    return std::nullopt;
}

bool DangerGuard::validate(const std::string& pattern) {
    return compile(pattern).has_value();
}

}  // namespace termix
