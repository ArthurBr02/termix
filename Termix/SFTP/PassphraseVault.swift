import Foundation

/// Demande et retient les passphrases de clés privées.
///
/// Le SFTP lit les clés lui-même, contrairement au terminal qui délègue tout à `ssh` et à l'agent.
/// Une clé chiffrée doit donc être déverrouillée ici — et le trousseau est le seul endroit où la
/// passphrase a le droit d'exister.
@MainActor
@Observable
final class PassphraseVault {
    struct Request: Identifiable {
        let id = UUID()
        let keyPath: String
        fileprivate let answer: (String?) -> Void

        var keyName: String { (keyPath as NSString).lastPathComponent }
    }

    private(set) var pending: Request?

    /// Fermeture à donner à `SFTPService`, qui tourne hors du main actor.
    nonisolated func provider() -> @Sendable (String) async -> String? {
        { [weak self] keyPath in await self?.passphrase(forKeyAt: keyPath) }
    }

    private func passphrase(forKeyAt keyPath: String) async -> String? {
        await withCheckedContinuation { continuation in
            // Une seule demande à la fois : deux feuilles pour la même clé se marcheraient dessus,
            // et la seconde opération réessaiera avec ce que la première aura déverrouillé.
            guard pending == nil else {
                continuation.resume(returning: nil)
                return
            }
            pending = Request(keyPath: keyPath) { continuation.resume(returning: $0) }
        }
    }

    func submit(_ passphrase: String, remember: Bool) {
        guard let request = pending else { return }
        pending = nil
        if remember {
            try? Keychain.set(passphrase, for: Keychain.passphraseAccount(forKeyAt: request.keyPath))
        }
        request.answer(passphrase)
    }

    func cancel() {
        guard let request = pending else { return }
        pending = nil
        request.answer(nil)
    }
}
