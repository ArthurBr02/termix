import Foundation

/// Le protocole SFTP version 3, encodé et décodé à la main.
///
/// Type pur : pas de réseau, pas de processus, pas d'UI. C'est ce qui permet d'éprouver le format
/// sans serveur — et c'est là que se joue la correction, un champ de longueur mal lu suffisant à
/// désynchroniser le flux pour de bon.
///
/// Version 3 et pas au-delà : c'est celle qu'`sftp-server` d'OpenSSH parle, partout.
enum SFTPWire {
    static let version: UInt32 = 3

    /// Au-delà, c'est que la longueur lue n'en est pas une. Le serveur d'OpenSSH n'envoie jamais
    /// plus de 256 Kio par paquet.
    static let maximumPacketLength: UInt32 = 4 * 1024 * 1024

    enum Kind: UInt8, Sendable {
        case initialize = 1
        case version = 2
        case open = 3
        case close = 4
        case read = 5
        case write = 6
        case lstat = 7
        case setstat = 9
        case opendir = 11
        case readdir = 12
        case remove = 13
        case mkdir = 14
        case rmdir = 15
        case realpath = 16
        case stat = 17
        case rename = 18
        case status = 101
        case handle = 102
        case data = 103
        case name = 104
        case attributes = 105
    }

    struct OpenFlags: OptionSet, Sendable {
        let rawValue: UInt32
        static let read = OpenFlags(rawValue: 0x0000_0001)
        static let write = OpenFlags(rawValue: 0x0000_0002)
        static let append = OpenFlags(rawValue: 0x0000_0004)
        static let create = OpenFlags(rawValue: 0x0000_0008)
        static let truncate = OpenFlags(rawValue: 0x0000_0010)
        static let exclusive = OpenFlags(rawValue: 0x0000_0020)
    }

    /// Attributs d'un fichier. Tout est optionnel : le serveur n'envoie que ce qu'il connaît, et
    /// c'est un jeu de drapeaux qui dit lesquels.
    struct Attributes: Equatable, Sendable {
        var size: UInt64?
        var uid: UInt32?
        var gid: UInt32?
        /// Mode complet, type de fichier compris.
        var permissions: UInt32?
        var accessed: Date?
        var modified: Date?

        static let none = Attributes()

        var encoded: [UInt8] {
            var flags: UInt32 = 0
            var body: [UInt8] = []
            if let size {
                flags |= 0x1
                body += SFTPWire.encode(size)
            }
            if let uid, let gid {
                flags |= 0x2
                body += SFTPWire.encode(uid) + SFTPWire.encode(gid)
            }
            if let permissions {
                flags |= 0x4
                body += SFTPWire.encode(permissions)
            }
            if let accessed, let modified {
                flags |= 0x8
                body += SFTPWire.encode(UInt32(accessed.timeIntervalSince1970))
                body += SFTPWire.encode(UInt32(modified.timeIntervalSince1970))
            }
            return SFTPWire.encode(flags) + body
        }
    }

    struct Name: Equatable, Sendable {
        var filename: String
        /// Ligne façon `ls -l`, que le serveur fabrique. Termix ne s'en sert pas — les attributs
        /// binaires disent la même chose sans ambiguïté — mais elle est dans le protocole.
        var longname: String
        var attributes: Attributes
    }

    enum StatusCode: UInt32, Sendable {
        case ok = 0
        case endOfFile = 1
        case noSuchFile = 2
        case permissionDenied = 3
        case failure = 4
        case badMessage = 5
        case noConnection = 6
        case connectionLost = 7
        case unsupported = 8

        var isSuccess: Bool { self == .ok }

        /// Message par défaut quand le serveur n'en fournit pas.
        var explanation: String {
            switch self {
            case .ok: "succès"
            case .endOfFile: "fin de fichier"
            case .noSuchFile: "fichier ou dossier introuvable"
            case .permissionDenied: "permission refusée"
            case .failure: "opération refusée par le serveur"
            case .badMessage: "message mal formé"
            case .noConnection: "pas de connexion"
            case .connectionLost: "connexion perdue"
            case .unsupported: "opération non prise en charge par ce serveur"
            }
        }
    }

    enum Response: Equatable, Sendable {
        case version(UInt32)
        case status(id: UInt32, code: StatusCode, message: String)
        case handle(id: UInt32, handle: [UInt8])
        case data(id: UInt32, bytes: [UInt8])
        case names(id: UInt32, entries: [Name])
        case attributes(id: UInt32, attributes: Attributes)

        /// Identifiant de la requête à laquelle cette réponse répond, `nil` pour `VERSION`.
        var id: UInt32? {
            switch self {
            case .version: nil
            case let .status(id, _, _), let .handle(id, _), let .data(id, _),
                 let .names(id, _), let .attributes(id, _):
                id
            }
        }
    }

    enum WireError: Error, Equatable, CustomStringConvertible {
        case truncated
        case unknownKind(UInt8)
        case oversized(UInt32)

        var description: String {
            switch self {
            case .truncated: "paquet SFTP tronqué"
            case let .unknownKind(kind): "type de paquet SFTP inconnu (\(kind))"
            case let .oversized(length): "longueur de paquet SFTP aberrante (\(length))"
            }
        }
    }

    // MARK: - Requêtes

    static func initialize() -> [UInt8] {
        frame(.initialize, body: encode(version))
    }

    static func path(_ kind: Kind, id: UInt32, path: String) -> [UInt8] {
        frame(kind, body: encode(id) + encode(path))
    }

    static func open(
        id: UInt32, path: String, flags: OpenFlags, attributes: Attributes = .none
    ) -> [UInt8] {
        frame(.open, body: encode(id) + encode(path) + encode(flags.rawValue) + attributes.encoded)
    }

    static func close(id: UInt32, handle: [UInt8]) -> [UInt8] {
        frame(.close, body: encode(id) + encode(handle))
    }

    static func readdir(id: UInt32, handle: [UInt8]) -> [UInt8] {
        frame(.readdir, body: encode(id) + encode(handle))
    }

    static func read(id: UInt32, handle: [UInt8], offset: UInt64, length: UInt32) -> [UInt8] {
        frame(.read, body: encode(id) + encode(handle) + encode(offset) + encode(length))
    }

    static func write(id: UInt32, handle: [UInt8], offset: UInt64, bytes: [UInt8]) -> [UInt8] {
        frame(.write, body: encode(id) + encode(handle) + encode(offset) + encode(bytes))
    }

    static func mkdir(id: UInt32, path: String, attributes: Attributes = .none) -> [UInt8] {
        frame(.mkdir, body: encode(id) + encode(path) + attributes.encoded)
    }

    static func setstat(id: UInt32, path: String, attributes: Attributes) -> [UInt8] {
        frame(.setstat, body: encode(id) + encode(path) + attributes.encoded)
    }

    static func rename(id: UInt32, from: String, to: String) -> [UInt8] {
        frame(.rename, body: encode(id) + encode(from) + encode(to))
    }

    // MARK: - Décodage

    /// Extrait la première trame complète du tampon, ou `nil` s'il en manque encore.
    ///
    /// C'est ici que se joue la solidité du flux : un paquet n'arrive pas d'un bloc, et deux
    /// paquets arrivent souvent ensemble.
    static func packet(from buffer: inout [UInt8]) throws(WireError) -> [UInt8]? {
        guard buffer.count >= 4 else { return nil }
        let length = buffer.prefix(4).reduce(UInt32(0)) { $0 << 8 | UInt32($1) }
        guard length > 0, length <= maximumPacketLength else { throw .oversized(length) }
        guard buffer.count >= 4 + Int(length) else { return nil }

        let packet = Array(buffer[4..<(4 + Int(length))])
        buffer.removeFirst(4 + Int(length))
        return packet
    }

    static func response(_ packet: [UInt8]) throws(WireError) -> Response {
        var reader = Reader(bytes: packet)
        guard let raw = reader.byte(), let kind = Kind(rawValue: raw) else {
            throw .unknownKind(packet.first ?? 0)
        }

        switch kind {
        case .version:
            guard let version = reader.integer() else { throw .truncated }
            return .version(version)

        case .status:
            guard let id = reader.integer(), let code = reader.integer() else { throw .truncated }
            // Le message et la langue peuvent manquer : certains serveurs s'arrêtent au code.
            let message = reader.string() ?? ""
            return .status(id: id, code: StatusCode(rawValue: code) ?? .failure, message: message)

        case .handle:
            guard let id = reader.integer(), let handle = reader.blob() else { throw .truncated }
            return .handle(id: id, handle: handle)

        case .data:
            guard let id = reader.integer(), let bytes = reader.blob() else { throw .truncated }
            return .data(id: id, bytes: bytes)

        case .name:
            guard let id = reader.integer(), let count = reader.integer() else { throw .truncated }
            var entries: [Name] = []
            for _ in 0..<count {
                guard let filename = reader.string(), let longname = reader.string(),
                      let attributes = reader.attributes()
                else { throw .truncated }
                entries.append(Name(filename: filename, longname: longname, attributes: attributes))
            }
            return .names(id: id, entries: entries)

        case .attributes:
            guard let id = reader.integer(), let attributes = reader.attributes() else {
                throw .truncated
            }
            return .attributes(id: id, attributes: attributes)

        default:
            throw .unknownKind(raw)
        }
    }

    // MARK: - Encodage primitif

    private static func frame(_ kind: Kind, body: [UInt8]) -> [UInt8] {
        let payload = [kind.rawValue] + body
        return encode(UInt32(payload.count)) + payload
    }

    static func encode(_ value: UInt32) -> [UInt8] {
        [UInt8(truncatingIfNeeded: value >> 24), UInt8(truncatingIfNeeded: value >> 16),
         UInt8(truncatingIfNeeded: value >> 8), UInt8(truncatingIfNeeded: value)]
    }

    static func encode(_ value: UInt64) -> [UInt8] {
        encode(UInt32(truncatingIfNeeded: value >> 32)) + encode(UInt32(truncatingIfNeeded: value))
    }

    /// Chaînes et blobs partagent le même cadre : une longueur puis les octets, sans terminateur.
    static func encode(_ bytes: [UInt8]) -> [UInt8] {
        encode(UInt32(bytes.count)) + bytes
    }

    static func encode(_ value: String) -> [UInt8] {
        encode(Array(value.utf8))
    }

    private struct Reader {
        let bytes: [UInt8]
        var offset = 0

        mutating func byte() -> UInt8? {
            guard offset < bytes.count else { return nil }
            defer { offset += 1 }
            return bytes[offset]
        }

        mutating func integer() -> UInt32? {
            guard offset + 4 <= bytes.count else { return nil }
            defer { offset += 4 }
            return bytes[offset..<(offset + 4)].reduce(UInt32(0)) { $0 << 8 | UInt32($1) }
        }

        mutating func long() -> UInt64? {
            guard let high = integer(), let low = integer() else { return nil }
            return UInt64(high) << 32 | UInt64(low)
        }

        mutating func take(_ count: Int) -> [UInt8]? {
            guard count >= 0, offset + count <= bytes.count else { return nil }
            defer { offset += count }
            return Array(bytes[offset..<(offset + count)])
        }

        mutating func blob() -> [UInt8]? {
            guard let length = integer() else { return nil }
            return take(Int(length))
        }

        mutating func string() -> String? {
            guard let raw = blob() else { return nil }
            return String(decoding: raw, as: UTF8.self)
        }

        mutating func attributes() -> Attributes? {
            guard let flags = integer() else { return nil }
            var attributes = Attributes()
            if flags & 0x1 != 0 {
                guard let size = long() else { return nil }
                attributes.size = size
            }
            if flags & 0x2 != 0 {
                guard let uid = integer(), let gid = integer() else { return nil }
                attributes.uid = uid
                attributes.gid = gid
            }
            if flags & 0x4 != 0 {
                guard let permissions = integer() else { return nil }
                attributes.permissions = permissions
            }
            if flags & 0x8 != 0 {
                guard let accessed = integer(), let modified = integer() else { return nil }
                attributes.accessed = Date(timeIntervalSince1970: TimeInterval(accessed))
                attributes.modified = Date(timeIntervalSince1970: TimeInterval(modified))
            }
            if flags & 0x8000_0000 != 0 {
                guard let count = integer() else { return nil }
                for _ in 0..<count {
                    guard blob() != nil, blob() != nil else { return nil }
                }
            }
            return attributes
        }
    }
}
