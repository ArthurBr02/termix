import Foundation

/// Document rangé sur disque, porteur de son numéro de schéma.
///
/// Le numéro accompagne les données plutôt que le code : c'est la seule façon de savoir, en lisant
/// un fichier, s'il vient d'une version antérieure — ou d'une version plus récente, cas où mieux
/// vaut refuser que réécrire par-dessus.
protocol StoredDocument: Codable, Sendable {
    static var filename: String { get }
    static var currentSchemaVersion: Int { get }
    var schemaVersion: Int { get }
}

enum StoreError: Error, Equatable, CustomStringConvertible {
    case schemaTooRecent(filename: String, found: Int, supported: Int)
    case unreadable(filename: String, reason: String)

    var description: String {
        switch self {
        case let .schemaTooRecent(filename, found, supported):
            """
            « \(filename) » a été écrit par une version plus récente de Termix \
            (schéma \(found), cette version en gère \(supported)). Le fichier est laissé intact.
            """
        case let .unreadable(filename, reason):
            "« \(filename) » est illisible : \(reason)"
        }
    }
}

/// Lecture et écriture des documents JSON de l'application.
///
/// `actor` : les entrées-sorties ne doivent pas bloquer l'interface, et deux fenêtres peuvent
/// enregistrer en même temps.
actor JSONStore {
    private let directory: URL

    /// - Parameter directory: dossier de travail ; `Application Support/Termix` par défaut.
    init(directory: URL? = nil) {
        self.directory = directory ?? Self.defaultDirectory()
    }

    /// Renvoie `nil` quand le fichier n'existe pas encore — cas normal d'une première ouverture.
    func load<T: StoredDocument>(_ type: T.Type) throws -> T? {
        let url = directory.appending(path: type.filename)
        guard FileManager.default.fileExists(atPath: url.path) else { return nil }

        let data: Data
        do {
            data = try Data(contentsOf: url)
        } catch {
            throw StoreError.unreadable(filename: type.filename, reason: error.localizedDescription)
        }

        // On lit d'abord le seul numéro de schéma : décoder le document entier avec un schéma
        // inconnu produirait des erreurs incompréhensibles, voire des données tronquées.
        let probe: SchemaProbe
        do {
            probe = try JSONDecoder().decode(SchemaProbe.self, from: data)
        } catch {
            throw StoreError.unreadable(filename: type.filename, reason: "numéro de schéma absent")
        }
        guard probe.schemaVersion <= type.currentSchemaVersion else {
            throw StoreError.schemaTooRecent(
                filename: type.filename,
                found: probe.schemaVersion,
                supported: type.currentSchemaVersion
            )
        }

        do {
            return try Self.makeDecoder().decode(type, from: data)
        } catch {
            throw StoreError.unreadable(filename: type.filename, reason: error.localizedDescription)
        }
    }

    func save<T: StoredDocument>(_ document: T) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)

        let encoder = Self.makeEncoder()
        let url = directory.appending(path: T.filename)
        // Écriture atomique : une coupure en cours d'écriture ne doit pas laisser un fichier
        // tronqué à la place des dispositions de l'utilisateur.
        try encoder.encode(document).write(to: url, options: .atomic)
    }

    // MARK: - Codage

    static func makeEncoder() -> JSONEncoder {
        let encoder = JSONEncoder()
        // Lisible et diffable : ces fichiers sont faits pour être inspectés à la main.
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        // Sans stratégie explicite, `Date` part en secondes depuis l'époque **d'Apple**. Illisible
        // à l'œil, et impossible à relire sans graver ce décalage dans toute autre implémentation.
        encoder.dateEncodingStrategy = .iso8601
        return encoder
    }

    static func makeDecoder() -> JSONDecoder {
        let decoder = JSONDecoder()
        // Les fichiers de schéma 1 portent des dates en nombre : on les accepte encore, sinon
        // l'installation existante devient illisible du jour au lendemain.
        decoder.dateDecodingStrategy = .custom { decoder in
            let container = try decoder.singleValueContainer()
            if let text = try? container.decode(String.self) {
                guard let date = ISO8601DateFormatter().date(from: text) else {
                    throw DecodingError.dataCorruptedError(
                        in: container, debugDescription: "date ISO-8601 illisible : « \(text) »"
                    )
                }
                return date
            }
            return Date(timeIntervalSinceReferenceDate: try container.decode(Double.self))
        }
        return decoder
    }

    private static func defaultDirectory() -> URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? FileManager.default.homeDirectoryForCurrentUser.appending(path: "Library/Application Support")
        return base.appending(path: "Termix")
    }

    private struct SchemaProbe: Decodable {
        let schemaVersion: Int
    }
}
