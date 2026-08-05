import Foundation
import Testing
@testable import Termix

@Suite("Fichier de clé privée")
struct PrivateKeyFileTests {

    /// Les clés sont fabriquées par `ssh-keygen` au moment du test : aucun matériel de clé n'entre
    /// dans le dépôt, et on éprouve le vrai format plutôt qu'une copie figée.
    private func generate(type: String, passphrase: String = "") throws -> String {
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-key-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: directory) }

        let path = directory.appending(path: "key").path
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/ssh-keygen")
        process.arguments = ["-q", "-t", type, "-N", passphrase, "-C", "termix-test", "-f", path]
        process.standardOutput = Pipe()
        process.standardError = Pipe()
        try process.run()
        process.waitUntilExit()
        try #require(process.terminationStatus == 0)

        return try String(contentsOfFile: path, encoding: .utf8)
    }

    @Test("Une clé Ed25519 en clair est reconnue")
    func detectsPlainEd25519() throws {
        let description = try PrivateKeyFile.describe(try generate(type: "ed25519"))
        #expect(description.type == .ed25519)
        #expect(!description.isEncrypted)
    }

    @Test("Une clé RSA en clair est reconnue")
    func detectsPlainRSA() throws {
        let description = try PrivateKeyFile.describe(try generate(type: "rsa"))
        #expect(description.type == .rsa)
        #expect(!description.isEncrypted)
    }

    @Test("Une clé ECDSA est reconnue, même si Citadel ne sait pas la lire")
    func detectsECDSA() throws {
        let description = try PrivateKeyFile.describe(try generate(type: "ecdsa"))
        #expect(description.type == .ecdsaP256)
    }

    @Test("Une clé protégée par passphrase est vue comme chiffrée")
    func detectsEncryptedKey() throws {
        // Ce qui décide si Termix doit demander une passphrase avant d'appeler Citadel : le type
        // reste lisible, seule la partie privée est chiffrée.
        let description = try PrivateKeyFile.describe(try generate(type: "ed25519", passphrase: "secret"))
        #expect(description.isEncrypted)
        #expect(description.cipher != nil)
        #expect(description.type == .ed25519)
    }

    @Test("Une clé publique n'est pas une clé privée")
    func rejectsPublicKey() {
        #expect(throws: PrivateKeyFile.ParseError.notAPrivateKey) {
            try PrivateKeyFile.describe("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5 arthur@mac")
        }
    }

    @Test("Un conteneur tronqué est refusé sans planter")
    func rejectsTruncatedContainer() throws {
        let key = try generate(type: "ed25519")
        let truncated = key.split(separator: "\n").prefix(2).joined(separator: "\n")
        #expect(throws: PrivateKeyFile.ParseError.self) {
            try PrivateKeyFile.describe(truncated + "\n-----END OPENSSH PRIVATE KEY-----")
        }
    }

    @Test("Un PEM hérité chiffré est reconnu comme tel")
    func detectsLegacyEncryptedPEM() throws {
        let description = try PrivateKeyFile.describe("""
        -----BEGIN RSA PRIVATE KEY-----
        Proc-Type: 4,ENCRYPTED
        DEK-Info: AES-128-CBC,0123456789ABCDEF

        AAAA
        -----END RSA PRIVATE KEY-----
        """)
        #expect(description.type == .rsa)
        #expect(description.isEncrypted)
    }

    // MARK: - Choix de la clé

    @Test("La clé de la fiche l'emporte, tilde développé")
    func fichesKeyWins() {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", identityFile: "~/.ssh/id_respiq")
        let candidates = PrivateKeyFile.candidates(for: host, home: "/Users/arthur")
        #expect(candidates == ["/Users/arthur/.ssh/id_respiq"])
    }

    @Test("Sans clé dans la fiche, les noms par défaut d'OpenSSH")
    func defaultsToOpenSSHNames() {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        let candidates = PrivateKeyFile.candidates(for: host, home: "/Users/arthur")
        #expect(candidates.first == "/Users/arthur/.ssh/id_ed25519")
        #expect(candidates.contains("/Users/arthur/.ssh/id_rsa"))
    }
}
