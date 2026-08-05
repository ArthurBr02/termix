import Foundation
import Security

/// Les secrets de Termix, et le seul endroit où ils ont le droit d'exister — règle non négociable
/// n°2. Rien ici ne part dans un JSON, un log, ou un message d'erreur.
enum Keychain {
    static let service = Bundle.main.bundleIdentifier ?? "com.arthurbratigny.Termix"

    enum KeychainError: Error, Equatable, CustomStringConvertible {
        case failed(OSStatus)

        var description: String {
            switch self {
            case let .failed(status):
                let message = SecCopyErrorMessageString(status, nil) as String? ?? "code \(status)"
                return "trousseau : \(message)"
            }
        }
    }

    /// Une passphrase appartient à la clé, pas à l'hôte : plusieurs fiches partagent un `id_ed25519`.
    static func passphraseAccount(forKeyAt path: String) -> String {
        "passphrase:\(path)"
    }

    static func passwordAccount(forHost id: UUID) -> String {
        "password:\(id.uuidString)"
    }

    static func secret(for account: String, service: String = Keychain.service) throws(KeychainError) -> String? {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne,
        ]
        var item: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &item)
        switch status {
        case errSecSuccess:
            guard let data = item as? Data else { return nil }
            return String(decoding: data, as: UTF8.self)
        case errSecItemNotFound:
            return nil
        default:
            throw .failed(status)
        }
    }

    static func set(_ secret: String, for account: String, service: String = Keychain.service) throws(KeychainError) {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        let data = Data(secret.utf8)
        let status = SecItemUpdate(query as CFDictionary, [kSecValueData as String: data] as CFDictionary)

        switch status {
        case errSecSuccess:
            return
        case errSecItemNotFound:
            var creation = query
            creation[kSecValueData as String] = data
            creation[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlocked
            let added = SecItemAdd(creation as CFDictionary, nil)
            if added != errSecSuccess { throw .failed(added) }
        default:
            throw .failed(status)
        }
    }

    static func remove(_ account: String, service: String = Keychain.service) throws(KeychainError) {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        let status = SecItemDelete(query as CFDictionary)
        if status != errSecSuccess, status != errSecItemNotFound { throw .failed(status) }
    }
}
