import Foundation

/// Une commande gardée sous la main, avec ses trous à remplir.
struct Snippet: Codable, Equatable, Sendable, Identifiable {
    var id: UUID
    var name: String
    /// Corps de la commande, `{{variable}}` compris.
    var body: String
    var note: String?
    /// Faux : la commande est déposée au prompt sans être validée. Le défaut, parce qu'un snippet
    /// se relit avant de partir — surtout quand il vise plusieurs machines.
    var sendsImmediately: Bool

    init(
        id: UUID = UUID(),
        name: String,
        body: String,
        note: String? = nil,
        sendsImmediately: Bool = false
    ) {
        self.id = id
        self.name = name
        self.body = body
        self.note = note
        self.sendsImmediately = sendsImmediately
    }

    var variables: [String] { SnippetTemplate.variables(in: body) }
}

struct SnippetsDocument: StoredDocument {
    static let filename = "snippets.json"
    static let currentSchemaVersion = 1

    var schemaVersion: Int = Self.currentSchemaVersion
    var snippets: [Snippet] = []
}

/// Les trous d'un snippet, et de quoi les boucher.
///
/// Type pur : c'est du texte vers du texte, sans magasin ni interface.
enum SnippetTemplate {
    /// Noms des variables, dans l'ordre d'apparition et sans doublon — c'est l'ordre des champs
    /// de la feuille de saisie.
    static func variables(in body: String) -> [String] {
        var seen: Set<String> = []
        var found: [String] = []
        for name in placeholders(in: body).map(\.name) where seen.insert(name).inserted {
            found.append(name)
        }
        return found
    }

    /// Remplace chaque `{{variable}}` par sa valeur.
    ///
    /// Une seule passe, jamais récursive : une valeur saisie qui contiendrait elle-même
    /// `{{autre}}` doit finir dans la commande telle quelle, pas être réinterprétée. Une variable
    /// sans valeur est laissée visible plutôt que remplacée par du vide — un `rm -rf {{chemin}}`
    /// devenu `rm -rf ` serait bien pire que la commande qui échoue.
    static func render(_ body: String, with values: [String: String]) -> String {
        var result = ""
        var cursor = body.startIndex

        for placeholder in placeholders(in: body) {
            result += body[cursor..<placeholder.range.lowerBound]
            if let value = values[placeholder.name], !value.isEmpty {
                result += value
            } else {
                result += body[placeholder.range]
            }
            cursor = placeholder.range.upperBound
        }
        result += body[cursor...]
        return result
    }

    private struct Placeholder {
        var name: String
        var range: Range<String.Index>
    }

    /// Repère les `{{ nom }}` bien formés. Un `{{` jamais refermé n'est pas un trou : c'est du
    /// texte, et le remplacer par quoi que ce soit serait une invention.
    private static func placeholders(in body: String) -> [Placeholder] {
        var found: [Placeholder] = []
        var index = body.startIndex

        while let open = body.range(of: "{{", range: index..<body.endIndex) {
            guard let close = body.range(of: "}}", range: open.upperBound..<body.endIndex) else {
                break
            }
            let name = body[open.upperBound..<close.lowerBound]
                .trimmingCharacters(in: .whitespaces)
            // `{{}}` ou `{{ }}` ne nomme rien ; un nom contenant une accolade vient d'une
            // imbrication qu'on ne cherche pas à comprendre.
            if !name.isEmpty, !name.contains("{"), !name.contains("}") {
                found.append(Placeholder(name: name, range: open.lowerBound..<close.upperBound))
            }
            index = close.upperBound
        }
        return found
    }
}
