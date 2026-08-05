import CryptoKit
import Foundation

/// Un fichier de crontab, analysé sans jamais être reformaté.
///
/// Type pur. Le fichier appartient à quelqu'un d'autre — un paquet Debian, un collègue, un
/// installeur — et Termix n'y touche que par plages d'octets : commentaires, lignes vides, ordre,
/// indentation, `MAILTO`, fin de ligne finale et lignes incomprises sont conservés tels quels.
/// Régénérer le fichier depuis un modèle perdrait tout ce qu'on n'a pas su lire.
struct CrontabDocument: Equatable, Sendable {
    /// Les deux dialectes ne se devinent pas, ils se déduisent du fichier qu'on a ouvert.
    ///
    /// `/etc/crontab` et `/etc/cron.d/*` insèrent un champ *utilisateur* entre l'horaire et la
    /// commande ; une crontab utilisateur, non. Lire l'un avec les règles de l'autre ferait passer
    /// le nom d'utilisateur pour le premier mot de la commande.
    enum Dialect: String, Equatable, Sendable {
        case user
        case system
    }

    /// Ce qu'une entrée planifie.
    struct Entry: Equatable, Sendable {
        /// Horaire tel qu'écrit : cinq champs, ou un raccourci `@…`.
        var schedule: String
        /// Utilisateur exécutant, dialecte système seulement.
        var user: String?
        /// Commande telle qu'écrite, `%` compris.
        var command: String

        /// Un `%` non échappé coupe la commande : la suite devient son entrée standard. Le dire
        /// vaut mieux que d'afficher une commande dont la moitié ne s'exécutera jamais telle quelle.
        var hasUnescapedPercent: Bool {
            var previous: Character?
            for character in command {
                if character == "%", previous != "\\" { return true }
                previous = character
            }
            return false
        }

        /// Ce que cron lancera vraiment, sans ce qui part sur l'entrée standard.
        var executedCommand: String {
            guard hasUnescapedPercent else { return command }
            var result = ""
            var previous: Character?
            for character in command {
                if character == "%", previous != "\\" { break }
                result.append(character)
                previous = character
            }
            return result
        }
    }

    /// Nature d'une ligne.
    enum Kind: Equatable, Sendable {
        case blank
        case comment
        case environment(name: String, value: String)
        case entry(Entry)
        /// Ligne qu'on n'a pas su découper. Elle reste affichée et éditable en texte brut, jamais
        /// masquée ni réécrite : c'est le fichier de quelqu'un d'autre.
        case unreadable(reason: String)
    }

    struct Row: Equatable, Sendable, Identifiable {
        /// Rang dans le fichier. Stable pour la durée du document, qui est relu après chaque
        /// écriture.
        let id: Int
        var kind: Kind
        /// Plage d'octets du contenu dans le fichier d'origine, terminateur de ligne exclu.
        var range: Range<Int>
        /// Contenu tel quel, terminateur exclu.
        var text: String
    }

    let source: Data
    let dialect: Dialect
    private(set) var rows: [Row]
    /// Fin de ligne majoritaire du fichier, réutilisée quand on en ajoute une.
    private(set) var lineTerminator: String

    /// Condensé du fichier lu, à comparer à celui du serveur avant d'appliquer un patch.
    ///
    /// Ce n'est pas un garde-fou de confort : appliquer des décalages périmés n'écrase pas la
    /// version de l'autre, ça insère des octets au milieu d'une autre ligne et produit un fichier
    /// que personne n'a écrit — et cron le lira dans la minute.
    var sha256: String {
        SHA256.hash(data: source).map { String(format: "%02x", $0) }.joined()
    }

    var entries: [Row] {
        rows.filter { if case .entry = $0.kind { true } else { false } }
    }

    // MARK: - Analyse

    static func parse(_ data: Data, dialect: Dialect) -> CrontabDocument {
        let bytes = [UInt8](data)
        var rows: [Row] = []
        var terminator = "\n"
        var index = 0
        var start = 0
        var id = 0

        func appendRow(contentEnd: Int) {
            var end = contentEnd
            // Un CRLF appartient au terminateur, pas au contenu : le laisser dedans ferait
            // apparaître un `\r` au bout de chaque commande dans l'interface.
            if end > start, bytes[end - 1] == 0x0d {
                end -= 1
                terminator = "\r\n"
            }
            let range = start..<end
            let text = String(decoding: bytes[range], as: UTF8.self)
            rows.append(Row(id: id, kind: classify(text, dialect: dialect), range: range, text: text))
            id += 1
        }

        while index < bytes.count {
            if bytes[index] == 0x0a {
                appendRow(contentEnd: index)
                start = index + 1
            }
            index += 1
        }
        // Dernière ligne sans saut final : elle existe, et le fichier doit se relire à l'identique.
        if start < bytes.count {
            appendRow(contentEnd: bytes.count)
        }

        return CrontabDocument(
            source: data, dialect: dialect, rows: rows, lineTerminator: terminator
        )
    }

    private static func classify(_ text: String, dialect: Dialect) -> Kind {
        let trimmed = text.trimmingCharacters(in: .whitespaces)
        if trimmed.isEmpty { return .blank }
        if trimmed.hasPrefix("#") { return .comment }

        if let assignment = environment(in: trimmed) { return assignment }

        var remainder = Substring(trimmed)
        let schedule: String

        if trimmed.hasPrefix("@") {
            guard let token = nextToken(&remainder) else {
                return .unreadable(reason: "raccourci sans commande")
            }
            schedule = token
        } else {
            var fields: [String] = []
            for _ in 0..<5 {
                guard let token = nextToken(&remainder) else {
                    return .unreadable(reason: "moins de cinq champs d'horaire")
                }
                fields.append(token)
            }
            schedule = fields.joined(separator: " ")
        }

        var user: String?
        if dialect == .system {
            guard let token = nextToken(&remainder) else {
                return .unreadable(reason: "utilisateur absent")
            }
            user = token
        }

        let command = String(remainder).trimmingCharacters(in: .whitespaces)
        guard !command.isEmpty else { return .unreadable(reason: "commande absente") }

        return .entry(Entry(schedule: schedule, user: user, command: command))
    }

    /// `NOM = valeur` en tête de ligne. Vixie les traite comme des affectations, pas des tâches.
    private static func environment(in text: String) -> Kind? {
        guard let equals = text.firstIndex(of: "=") else { return nil }
        let name = text[text.startIndex..<equals].trimmingCharacters(in: .whitespaces)
        guard !name.isEmpty,
              name.allSatisfy({ $0.isLetter || $0.isNumber || $0 == "_" }),
              let first = name.first, first.isLetter || first == "_"
        else { return nil }
        let value = String(text[text.index(after: equals)...]).trimmingCharacters(in: .whitespaces)
        return .environment(name: name, value: value)
    }

    private static func nextToken(_ remainder: inout Substring) -> String? {
        while let first = remainder.first, first == " " || first == "\t" {
            remainder = remainder.dropFirst()
        }
        guard !remainder.isEmpty else { return nil }
        let end = remainder.firstIndex(where: { $0 == " " || $0 == "\t" }) ?? remainder.endIndex
        let token = String(remainder[remainder.startIndex..<end])
        remainder = remainder[end...]
        return token.isEmpty ? nil : token
    }

    // MARK: - Écriture chirurgicale

    /// Le fichier tel qu'il est. Relire puis re-rendre doit redonner l'octet près.
    var rendered: Data { source }

    /// Remplace le contenu d'une ligne, et rien d'autre.
    func patched(_ rowID: Int, with text: String) -> Data? {
        guard let row = rows.first(where: { $0.id == rowID }) else { return nil }
        var result = source
        result.replaceSubrange(row.range, with: Data(text.utf8))
        return result
    }

    /// Supprime une ligne et son terminateur.
    func removing(_ rowID: Int) -> Data? {
        guard let row = rows.first(where: { $0.id == rowID }) else { return nil }
        var end = row.range.upperBound
        let bytes = [UInt8](source)
        if end < bytes.count, bytes[end] == 0x0d { end += 1 }
        if end < bytes.count, bytes[end] == 0x0a {
            end += 1
        } else if row.range.lowerBound > 0 {
            // Dernière ligne du fichier : c'est le saut qui la précède qui doit partir, sinon on
            // laisse une ligne vide là où il y avait une tâche.
            var start = row.range.lowerBound
            if start > 0, bytes[start - 1] == 0x0a { start -= 1 }
            if start > 0, bytes[start - 1] == 0x0d { start -= 1 }
            var result = source
            result.replaceSubrange(start..<end, with: Data())
            return result
        }
        var result = source
        result.replaceSubrange(row.range.lowerBound..<end, with: Data())
        return result
    }

    /// Ajoute une ligne à la fin, en rétablissant le saut de ligne final s'il manquait.
    func appending(_ text: String) -> Data {
        var result = source
        let bytes = [UInt8](source)
        if let last = bytes.last, last != 0x0a {
            result.append(contentsOf: Data(lineTerminator.utf8))
        }
        result.append(contentsOf: Data(text.utf8))
        result.append(contentsOf: Data(lineTerminator.utf8))
        return result
    }

    /// Rend la ligne correspondant à une entrée, dans le dialecte du document.
    func line(for entry: Entry) -> String {
        switch dialect {
        case .user:
            "\(entry.schedule) \(entry.command)"
        case .system:
            "\(entry.schedule) \(entry.user ?? "root") \(entry.command)"
        }
    }
}
