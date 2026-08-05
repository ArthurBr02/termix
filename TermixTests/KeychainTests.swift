import Foundation
import Testing
@testable import Termix

@Suite("Trousseau", .serialized)
struct KeychainTests {
    /// Service distinct du vrai : ces tests ne doivent pas croiser les secrets de l'utilisateur.
    private let service = "com.arthurbratigny.Termix.tests"

    @Test("Écrire, relire, effacer")
    func roundTrip() throws {
        let account = "test-\(UUID().uuidString)"
        defer { try? Keychain.remove(account, service: service) }

        try Keychain.set("passphrase", for: account, service: service)
        #expect(try Keychain.secret(for: account, service: service) == "passphrase")

        try Keychain.remove(account, service: service)
        #expect(try Keychain.secret(for: account, service: service) == nil)
    }

    @Test("Réécrire remplace au lieu d'empiler")
    func updateReplaces() throws {
        let account = "test-\(UUID().uuidString)"
        defer { try? Keychain.remove(account, service: service) }

        try Keychain.set("avant", for: account, service: service)
        try Keychain.set("après", for: account, service: service)
        #expect(try Keychain.secret(for: account, service: service) == "après")
    }

    @Test("Un secret absent vaut nil, pas une erreur")
    func missingSecretIsNil() throws {
        #expect(try Keychain.secret(for: "absent-\(UUID().uuidString)", service: service) == nil)
    }

    @Test("Effacer un compte absent n'est pas une erreur")
    func removingMissingIsFine() throws {
        try Keychain.remove("absent-\(UUID().uuidString)", service: service)
    }

    @Test("Une passphrase est rangée sous la clé, pas sous l'hôte")
    func passphraseAccountFollowsTheKey() {
        // Plusieurs fiches partagent un même `id_ed25519` : la ranger par hôte ferait redemander
        // la même passphrase autant de fois qu'il y a de serveurs.
        #expect(Keychain.passphraseAccount(forKeyAt: "/Users/a/.ssh/id_ed25519")
            == "passphrase:/Users/a/.ssh/id_ed25519")
    }
}
