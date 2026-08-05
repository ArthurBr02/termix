import Foundation
import Testing
@testable import Termix

@Suite("Protocole SFTP")
struct SFTPWireTests {

    // MARK: - Trames

    @Test("Une trame annonce sa longueur, sans se compter elle-même")
    func frameLength() {
        let packet = SFTPWire.initialize()
        // 4 octets de longueur + type + version = 9, la longueur annoncée étant 5.
        #expect(packet.count == 9)
        #expect(Array(packet.prefix(4)) == [0, 0, 0, 5])
        #expect(packet[4] == SFTPWire.Kind.initialize.rawValue)
    }

    @Test("Un paquet incomplet n'est pas rendu, et rien n'est consommé")
    func incompletePacketIsKept() throws {
        var buffer = Array(SFTPWire.initialize().prefix(6))
        let before = buffer
        #expect(try SFTPWire.packet(from: &buffer) == nil)
        #expect(buffer == before)
    }

    @Test("Deux paquets collés sont rendus l'un après l'autre")
    func consecutivePackets() throws {
        // Le cas courant : le tuyau ne respecte aucune frontière de message.
        var buffer = SFTPWire.initialize() + SFTPWire.path(.realpath, id: 7, path: "/tmp")
        let first = try SFTPWire.packet(from: &buffer)
        let second = try SFTPWire.packet(from: &buffer)

        #expect(first?.first == SFTPWire.Kind.initialize.rawValue)
        #expect(second?.first == SFTPWire.Kind.realpath.rawValue)
        #expect(buffer.isEmpty)
        #expect(try SFTPWire.packet(from: &buffer) == nil)
    }

    @Test("Un paquet arrivé en deux morceaux se recolle")
    func splitPacket() throws {
        let whole = SFTPWire.path(.stat, id: 3, path: "/etc/hosts")
        var buffer = Array(whole.prefix(7))
        #expect(try SFTPWire.packet(from: &buffer) == nil)

        buffer += whole.dropFirst(7)
        let packet = try #require(try SFTPWire.packet(from: &buffer))
        #expect(packet == Array(whole.dropFirst(4)))
    }

    @Test("Une longueur aberrante est refusée plutôt que crue")
    func rejectsOversizedLength() {
        // Sans cette borne, un octet perdu ferait attendre 4 Gio et bloquerait le transport.
        var buffer: [UInt8] = [0xFF, 0xFF, 0xFF, 0xFF]
        #expect(throws: SFTPWire.WireError.self) { try SFTPWire.packet(from: &buffer) }
    }

    // MARK: - Réponses

    @Test("STATUS porte son code et son message")
    func decodesStatus() throws {
        let packet = [SFTPWire.Kind.status.rawValue]
            + SFTPWire.encode(UInt32(42))
            + SFTPWire.encode(UInt32(3))
            + SFTPWire.encode("Permission denied")
        #expect(try SFTPWire.response(packet)
            == .status(id: 42, code: .permissionDenied, message: "Permission denied"))
    }

    @Test("Un STATUS sans message reste lisible")
    func decodesBareStatus() throws {
        // Certains serveurs s'arrêtent au code ; le message et la langue sont facultatifs.
        let packet = [SFTPWire.Kind.status.rawValue]
            + SFTPWire.encode(UInt32(1)) + SFTPWire.encode(UInt32(0))
        #expect(try SFTPWire.response(packet) == .status(id: 1, code: .ok, message: ""))
    }

    @Test("Un code de statut inconnu vaut échec, pas plantage")
    func unknownStatusCodeFallsBack() throws {
        let packet = [SFTPWire.Kind.status.rawValue]
            + SFTPWire.encode(UInt32(1)) + SFTPWire.encode(UInt32(9999))
        guard case let .status(_, code, _) = try SFTPWire.response(packet) else {
            Issue.record("statut attendu")
            return
        }
        #expect(code == .failure)
    }

    @Test("HANDLE rend des octets bruts, pas du texte")
    func decodesHandle() throws {
        // Un handle est opaque : il contient volontiers des octets non UTF-8.
        let handle: [UInt8] = [0x00, 0xFF, 0x10, 0x80]
        let packet = [SFTPWire.Kind.handle.rawValue]
            + SFTPWire.encode(UInt32(5)) + SFTPWire.encode(handle)
        #expect(try SFTPWire.response(packet) == .handle(id: 5, handle: handle))
    }

    @Test("DATA rend le contenu tel quel")
    func decodesData() throws {
        let bytes: [UInt8] = [1, 2, 3, 0, 255]
        let packet = [SFTPWire.Kind.data.rawValue]
            + SFTPWire.encode(UInt32(9)) + SFTPWire.encode(bytes)
        #expect(try SFTPWire.response(packet) == .data(id: 9, bytes: bytes))
    }

    @Test("NAME rend chaque entrée avec ses attributs")
    func decodesNames() throws {
        var attributes = SFTPWire.Attributes()
        attributes.size = 4096
        attributes.permissions = 0o040755
        attributes.accessed = Date(timeIntervalSince1970: 1_700_000_000)
        attributes.modified = Date(timeIntervalSince1970: 1_700_000_100)

        let packet = [SFTPWire.Kind.name.rawValue]
            + SFTPWire.encode(UInt32(2))
            + SFTPWire.encode(UInt32(2))
            + SFTPWire.encode("srv") + SFTPWire.encode("drwxr-xr-x  2 root root") + attributes.encoded
            + SFTPWire.encode("note.txt") + SFTPWire.encode("-rw-r--r--") + SFTPWire.Attributes().encoded

        guard case let .names(id, entries) = try SFTPWire.response(packet) else {
            Issue.record("NAME attendu")
            return
        }
        #expect(id == 2)
        #expect(entries.count == 2)
        #expect(entries[0].filename == "srv")
        #expect(entries[0].attributes.size == 4096)
        #expect(entries[0].attributes.permissions == 0o040755)
        #expect(entries[0].attributes.modified == Date(timeIntervalSince1970: 1_700_000_100))
        // Une entrée sans attribut n'est pas une entrée cassée.
        #expect(entries[1].attributes.size == nil)
    }

    @Test("Les attributs font l'aller-retour")
    func attributesRoundTrip() throws {
        var attributes = SFTPWire.Attributes()
        attributes.size = 1234
        attributes.uid = 501
        attributes.gid = 20
        attributes.permissions = 0o100644
        attributes.accessed = Date(timeIntervalSince1970: 1_600_000_000)
        attributes.modified = Date(timeIntervalSince1970: 1_600_000_001)

        let packet = [SFTPWire.Kind.attributes.rawValue]
            + SFTPWire.encode(UInt32(1)) + attributes.encoded
        #expect(try SFTPWire.response(packet) == .attributes(id: 1, attributes: attributes))
    }

    @Test("Des attributs étendus ne désynchronisent pas la lecture")
    func skipsExtendedAttributes() throws {
        // Le drapeau EXTENDED est suivi de paires de chaînes : les sauter n'est pas facultatif,
        // sinon tout ce qui suit dans le paquet est lu de travers.
        let extended = SFTPWire.encode(UInt32(0x8000_0001))
            + SFTPWire.encode(UInt64(7))
            + SFTPWire.encode(UInt32(1))
            + SFTPWire.encode("clé") + SFTPWire.encode("valeur")
        let packet = [SFTPWire.Kind.attributes.rawValue] + SFTPWire.encode(UInt32(4)) + extended

        guard case let .attributes(id, attributes) = try SFTPWire.response(packet) else {
            Issue.record("ATTRS attendu")
            return
        }
        #expect(id == 4)
        #expect(attributes.size == 7)
    }

    @Test("Une réponse tronquée est signalée")
    func rejectsTruncatedResponse() {
        let packet = [SFTPWire.Kind.handle.rawValue] + SFTPWire.encode(UInt32(1)) + [0, 0]
        #expect(throws: SFTPWire.WireError.truncated) { try SFTPWire.response(packet) }
    }

    @Test("Un type de réponse inconnu est refusé")
    func rejectsUnknownKind() {
        #expect(throws: SFTPWire.WireError.self) { try SFTPWire.response([200, 0, 0, 0, 1]) }
    }

    // MARK: - Requêtes

    @Test("Une requête de chemin porte son identifiant puis son chemin")
    func encodesPathRequest() {
        let packet = SFTPWire.path(.opendir, id: 12, path: "/var/log")
        #expect(packet[4] == SFTPWire.Kind.opendir.rawValue)
        #expect(Array(packet[5..<9]) == SFTPWire.encode(UInt32(12)))
        #expect(Array(packet[9...]) == SFTPWire.encode("/var/log"))
    }

    @Test("Un chemin accentué voyage en UTF-8, longueur en octets")
    func encodesUTF8Path() {
        // La longueur est en octets, pas en caractères : « é » en fait deux.
        let packet = SFTPWire.path(.stat, id: 1, path: "/tmp/été")
        let length = Array(packet[9..<13]).reduce(UInt32(0)) { $0 << 8 | UInt32($1) }
        #expect(length == UInt32("/tmp/été".utf8.count))
        #expect(length == 10)
    }

    @Test("Les drapeaux d'ouverture se combinent")
    func openFlags() {
        let flags: SFTPWire.OpenFlags = [.write, .create, .truncate]
        #expect(flags.rawValue == 0x1A)
    }

    @Test("Une écriture porte son décalage sur 64 bits")
    func encodesWriteOffset() {
        let packet = SFTPWire.write(id: 1, handle: [9], offset: 0x1_0000_0000, bytes: [7])
        // 4 (longueur) + 1 (type) + 4 (id) + 4+1 (handle) = 14, puis 8 octets de décalage.
        #expect(Array(packet[14..<22]) == [0, 0, 0, 1, 0, 0, 0, 0])
    }
}
