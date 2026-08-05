import Foundation

/// Ce qu'un conteneur de clé privée annonce en clair : son type et son chiffre. Rien de secret n'en
/// sort. Citadel a bien une détection de type, mais elle saute le nom du chiffre — or « faut-il une
/// passphrase ? » doit se savoir avant de lui tendre quoi que ce soit.
enum PrivateKeyFile {
    enum KeyType: String, Equatable, Sendable {
        case ed25519 = "ssh-ed25519"
        case rsa = "ssh-rsa"
        case ecdsaP256 = "ecdsa-sha2-nistp256"
        case ecdsaP384 = "ecdsa-sha2-nistp384"
        case ecdsaP521 = "ecdsa-sha2-nistp521"

        var displayName: String {
            switch self {
            case .ed25519: "Ed25519"
            case .rsa: "RSA"
            case .ecdsaP256: "ECDSA P-256"
            case .ecdsaP384: "ECDSA P-384"
            case .ecdsaP521: "ECDSA P-521"
            }
        }
    }

    struct Description: Equatable, Sendable {
        var type: KeyType?
        /// `nil` pour une clé en clair.
        var cipher: String?
        /// Type annoncé mais inconnu, pour pouvoir le nommer au lieu de se taire.
        var unknownType: String?

        var isEncrypted: Bool { cipher != nil }
    }

    enum ParseError: Error, Equatable, CustomStringConvertible {
        case notAPrivateKey
        case malformed

        var description: String {
            switch self {
            case .notAPrivateKey: "ce fichier n'est pas une clé privée SSH"
            case .malformed: "clé privée illisible"
            }
        }
    }

    /// Noms de clés qu'`ssh` essaie de lui-même quand aucune n'est indiquée.
    static let defaultKeyNames = ["id_ed25519", "id_ecdsa", "id_ecdsa_sk", "id_ed25519_sk", "id_rsa"]

    /// Ne rien trouver n'est pas une anomalie : c'est le cas d'une clé tenue par l'agent ou par
    /// une YubiKey, dont `/usr/bin/ssh` s'accommode et pas une bibliothèque.
    static func candidates(for host: TermixHost, home: String) -> [String] {
        if let identityFile = host.identityFile, !identityFile.isEmpty {
            return [(identityFile as NSString).expandingTildeInPath]
        }
        return defaultKeyNames.map { "\(home)/.ssh/\($0)" }
    }

    /// Décrit une clé à partir du texte du fichier.
    static func describe(_ text: String) throws(ParseError) -> Description {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)

        if trimmed.hasPrefix("-----BEGIN OPENSSH PRIVATE KEY-----") {
            return try describeOpenSSH(trimmed)
        }
        // PEM d'OpenSSL et PKCS#8 : l'en-tête annonce le chiffrement, ce qui suffit ici.
        if let header = trimmed.split(separator: "\n").first, header.hasPrefix("-----BEGIN") {
            if header.contains("ENCRYPTED PRIVATE KEY") {
                return Description(type: nil, cipher: "pkcs8")
            }
            let isEncrypted = trimmed.contains("Proc-Type: 4,ENCRYPTED")
            let type: KeyType? = header.contains("RSA PRIVATE KEY") ? .rsa : nil
            return Description(
                type: type,
                cipher: isEncrypted ? "pem" : nil,
                unknownType: type == nil ? String(header) : nil
            )
        }
        throw .notAPrivateKey
    }

    // MARK: - Conteneur OpenSSH

    private static let magic = Array("openssh-key-v1\0".utf8)

    private static func describeOpenSSH(_ text: String) throws(ParseError) -> Description {
        let body = text
            .split(separator: "\n")
            .filter { !$0.hasPrefix("-----") }
            .joined()
        guard let data = Data(base64Encoded: body, options: .ignoreUnknownCharacters) else {
            throw .malformed
        }

        var reader = Reader(bytes: Array(data))
        guard reader.take(magic.count) == magic else { throw .malformed }
        guard let cipher = reader.string(),
              reader.string() != nil,      // nom de la KDF
              reader.data() != nil,        // options de la KDF
              reader.integer() != nil,     // nombre de clés
              let publicKey = reader.data()
        else { throw .malformed }

        var keyReader = Reader(bytes: publicKey)
        guard let rawType = keyReader.string() else { throw .malformed }

        return Description(
            type: KeyType(rawValue: rawType),
            cipher: cipher == "none" ? nil : cipher,
            unknownType: KeyType(rawValue: rawType) == nil ? rawType : nil
        )
    }

    /// Format SSH : entiers 32 bits en gros-boutien, chacun préfixant sa charge.
    private struct Reader {
        let bytes: [UInt8]
        var offset = 0

        mutating func take(_ count: Int) -> [UInt8]? {
            guard offset + count <= bytes.count, count >= 0 else { return nil }
            defer { offset += count }
            return Array(bytes[offset..<(offset + count)])
        }

        mutating func integer() -> UInt32? {
            guard let raw = take(4) else { return nil }
            return raw.reduce(UInt32(0)) { $0 << 8 | UInt32($1) }
        }

        mutating func data() -> [UInt8]? {
            guard let length = integer(), length <= UInt32(bytes.count) else { return nil }
            return take(Int(length))
        }

        mutating func string() -> String? {
            guard let raw = data() else { return nil }
            return String(decoding: raw, as: UTF8.self)
        }
    }
}
