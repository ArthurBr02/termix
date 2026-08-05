import Foundation

/// Un motif jugé dangereux, avec de quoi l'expliquer plutôt que de bloquer sans raison.
struct DangerRule: Codable, Equatable, Sendable, Identifiable {
    var id: UUID
    /// Identifiant stable des règles livrées avec Termix, `nil` pour celles de l'utilisateur.
    /// Sert à retrouver une règle intégrée dans un fichier écrit par une version antérieure,
    /// sans écraser l'état activé/désactivé que l'utilisateur lui a donné.
    var key: String?
    var name: String
    /// Expression régulière cherchée dans la ligne validée.
    var pattern: String
    var isEnabled: Bool

    var isBuiltIn: Bool { key != nil }

    init(id: UUID = UUID(), key: String? = nil, name: String, pattern: String, isEnabled: Bool = true) {
        self.id = id
        self.key = key
        self.name = name
        self.pattern = pattern
        self.isEnabled = isEnabled
    }
}

extension DangerRule {
    /// Les règles livrées. Elles se désactivent mais ne se suppriment pas : une liste vide par
    /// accident ferait croire à une protection encore active.
    ///
    /// Chaque motif exige les *drapeaux* de la commande, pas seulement son nom : `rm -i vieux.log`
    /// et `git rm --cached` ne doivent rien déclencher, sinon la confirmation devient un réflexe
    /// qu'on valide sans lire.
    static let builtIn: [DangerRule] = [
        DangerRule(
            key: "rm-recursive-force",
            name: "Suppression récursive forcée",
            // Deux prédictions indépendantes sur la même suite de drapeaux : `-rf`, `-fr`, `-r -f`
            // et `--recursive --force` tombent tous dedans, dans n'importe quel ordre.
            pattern: #"\brm\b(?=(\s+-\S+)*\s+(-[a-zA-Z]*[rR]|--recursive))(?=(\s+-\S+)*\s+(-[a-zA-Z]*f|--force))"#
        ),
        DangerRule(
            key: "dd-to-device",
            name: "Écriture directe sur un périphérique",
            pattern: #"\bdd\b[^;|&]*\bof=/dev/"#
        ),
        DangerRule(
            key: "redirect-to-disk",
            name: "Redirection vers un disque",
            pattern: #">\s*/dev/(sd|hd|vd|nvme|disk|rdisk)"#
        ),
        DangerRule(
            key: "mkfs",
            name: "Formatage d'un système de fichiers",
            pattern: #"\b(mkfs(\.[a-z0-9]+)?|mke2fs|newfs)\b"#
        ),
        DangerRule(
            key: "diskutil-erase",
            name: "Effacement d'un disque",
            pattern: #"(?i)\bdiskutil\s+(erase\w*|zerodisk|reformat|partitiondisk)\b"#
        ),
        DangerRule(
            key: "systemctl-stop",
            name: "Arrêt ou désactivation d'un service",
            pattern: #"\b(systemctl\b[^;|&]*\b(stop|disable|mask)|service\s+\S+\s+stop)\b"#
        ),
        DangerRule(
            key: "sql-drop",
            name: "Suppression d'objet SQL",
            // L'objet visé est exigé : sans lui, `grep -rn drop table.sql` déclencherait la
            // confirmation, et une instruction SQL sans nom de table n'existe de toute façon pas.
            pattern: #"(?i)\b(drop|truncate)\s+(table|database|schema)\s+\S"#
        ),
        DangerRule(
            key: "power",
            name: "Arrêt ou redémarrage de la machine",
            pattern: #"\b(reboot|poweroff|halt|shutdown|init\s+0)\b"#
        ),
        DangerRule(
            key: "chown-chmod-recursive-root",
            name: "Changement de droits récursif à la racine",
            pattern: #"\b(chmod|chown)\b(\s+-\S+)*\s+-[a-zA-Z]*R[a-zA-Z]*\b[^;|&]*\s/(\s|$)"#
        ),
    ]
}

/// Décide si une ligne de commande mérite une confirmation avant d'être envoyée.
///
/// Type pur : il ne connaît ni les panes, ni les hôtes, ni le moment où la question se pose. C'est
/// l'appelant qui restreint le contrôle aux hôtes marqués production.
struct DangerGuard {
    /// Une règle qui a répondu, et le texte exact qui l'a déclenchée — l'utilisateur doit pouvoir
    /// vérifier lui-même que la détection n'est pas absurde.
    struct Match: Equatable, Sendable {
        var rule: DangerRule
        var matched: String
    }

    var rules: [DangerRule]

    init(rules: [DangerRule] = DangerRule.builtIn) {
        self.rules = rules
    }

    /// Première règle activée que la ligne déclenche, `nil` si elle est anodine.
    ///
    /// Une règle dont le motif ne compile pas est ignorée : elle vient d'un fichier éditable à la
    /// main, et une expression fautive ne doit pas condamner les huit autres.
    func evaluate(_ line: String) -> Match? {
        let command = line.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !command.isEmpty else { return nil }

        for rule in rules where rule.isEnabled {
            guard let regex = try? NSRegularExpression(pattern: rule.pattern) else { continue }
            let range = NSRange(command.startIndex..., in: command)
            guard let match = regex.firstMatch(in: command, range: range),
                  let matched = Range(match.range, in: command)
            else { continue }
            return Match(rule: rule, matched: String(command[matched]))
        }
        return nil
    }

    /// Vérifie qu'un motif saisi par l'utilisateur compile, avant de l'enregistrer.
    static func validate(pattern: String) throws {
        _ = try NSRegularExpression(pattern: pattern)
    }
}
