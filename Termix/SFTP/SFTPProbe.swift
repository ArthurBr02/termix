import Citadel
import Foundation
import NIOCore

/// **Spike du jalon J3** : Citadel sait-il ouvrir un SFTP sur un vrai serveur avec la vraie clé de
/// l'utilisateur ? C'est le risque n°1 du plan, et la sonde nomme le repli à prendre si la réponse
/// est non. Strictement en lecture : `realpath` puis un listage.
enum SFTPProbe {
    struct Report: Sendable {
        var host: String
        var steps: [Step]
        var verdict: String
        var succeeded: Bool
    }

    struct Step: Sendable, Identifiable {
        var id = UUID()
        var label: String
        var detail: String
        var isSuccess: Bool
    }

    private static let timeout = TimeAmount.seconds(15)

    static func run(
        host: TermixHost,
        home: String = FileManager.default.homeDirectoryForCurrentUser.path,
        passphrase: String? = nil
    ) async -> Report {
        var steps: [Step] = []

        func fail(_ label: String, _ detail: String, verdict: String) -> Report {
            steps.append(Step(label: label, detail: detail, isSuccess: false))
            return Report(host: host.name, steps: steps, verdict: verdict, succeeded: false)
        }

        // 1. Trouver un fichier de clé — c'est ici que se joue le scénario redouté.
        let candidates = PrivateKeyFile.candidates(for: host, home: home)
        guard let path = candidates.first(where: { FileManager.default.fileExists(atPath: $0) }),
              let text = try? String(contentsOfFile: path, encoding: .utf8)
        else {
            return fail(
                "Clé privée",
                "aucun fichier lisible parmi : \(candidates.joined(separator: ", "))",
                verdict: "Pas de clé sur disque : elle est tenue par l'agent ou par une YubiKey, "
                    + "et Citadel ne sait s'en servir ni dans un cas ni dans l'autre. Repli (a) — "
                    + "tunnel « ssh -N -L » ouvert par /usr/bin/ssh, puis Citadel dedans."
            )
        }

        let description: PrivateKeyFile.Description
        do {
            description = try PrivateKeyFile.describe(text)
        } catch {
            return fail("Clé privée", "\(path) : \(error)", verdict: "Clé illisible : \(error).")
        }

        let typeName = description.type?.displayName ?? description.unknownType ?? "type inconnu"
        steps.append(Step(
            label: "Clé privée",
            detail: "\((path as NSString).abbreviatingWithTildeInPath) — \(typeName)"
                + (description.isEncrypted ? ", chiffrée" : ", en clair"),
            isSuccess: true
        ))

        // 2. Le Keychain n'est pas encore livré : une clé chiffrée s'arrête ici.
        if description.isEncrypted, passphrase == nil {
            return fail(
                "Passphrase",
                "la clé est chiffrée et aucune passphrase n'a été fournie",
                verdict: "Clé protégée par passphrase : à reprendre une fois le Keychain livré. "
                    + "Le terminal, lui, s'en sort par l'agent."
            )
        }

        let user = host.user ?? NSUserName()
        let authentication: SSHAuthenticationMethod
        do {
            authentication = try method(
                for: description.type, user: user, key: text, passphrase: passphrase
            )
        } catch {
            return fail(
                "Lecture de la clé",
                String(describing: error),
                verdict: "Citadel n'a pas su relire cette clé \(typeName) : "
                    + "\(error). Repli (a) ou (b) selon la cause."
            )
        }
        steps.append(Step(label: "Lecture de la clé", detail: "acceptée par Citadel", isSuccess: true))

        if host.proxyJumpID != nil {
            steps.append(Step(
                label: "Rebond",
                detail: "non emprunté par la sonde — la connexion est directe",
                isSuccess: true
            ))
        }

        let client: SSHClient
        do {
            client = try await SSHClient.connect(
                host: host.hostName,
                port: host.port ?? 22,
                authenticationMethod: authentication,
                // Spike seulement : `SFTPService` vérifiera known_hosts, ou passera par le tunnel
                // du repli (a) où /usr/bin/ssh l'a déjà fait.
                hostKeyValidator: .acceptAnything(),
                reconnect: .never,
                connectTimeout: timeout
            )
        } catch {
            return fail(
                "Connexion",
                String(describing: error),
                verdict: "Citadel n'a pas pu s'authentifier : \(error). C'est le scénario prévu au "
                    + "plan — repli (a), tunnel « ssh -N -L » puis Citadel dedans."
            )
        }
        steps.append(Step(label: "Connexion", detail: "authentifié en tant que \(user)", isSuccess: true))

        var sftpFailure: String?
        do {
            let sftp = try await client.openSFTP()
            let realPath = try await sftp.getRealPath(atPath: ".")
            let entries = try await sftp.listDirectory(atPath: realPath)
            let count = entries.reduce(0) { $0 + $1.components.count }
            steps.append(Step(label: "Sous-système SFTP", detail: "ouvert", isSuccess: true))
            steps.append(Step(
                label: "Listage",
                detail: "\(realPath) — \(count) entrée(s)",
                isSuccess: true
            ))
            try await sftp.close()
        } catch {
            sftpFailure = String(describing: error)
        }
        try? await client.close()

        if let sftpFailure {
            return fail(
                "Sous-système SFTP",
                sftpFailure,
                verdict: "L'authentification passe mais le SFTP échoue : \(sftpFailure). "
                    + "Vérifier que le serveur active bien le sous-système sftp."
            )
        }

        return Report(
            host: host.name,
            steps: steps,
            verdict: "Citadel fonctionne avec cette clé et ce serveur : SFTPService peut être écrit "
                + "sur Citadel, sans repli.",
            succeeded: true
        )
    }

    /// Citadel 0.12.1 ne sait relire que l'Ed25519 et le RSA : ses méthodes `p256`/`p384`/`p521`
    /// existent, mais aucune ne peut charger la clé depuis un fichier OpenSSH.
    private static func method(
        for type: PrivateKeyFile.KeyType?,
        user: String,
        key: String,
        passphrase: String?
    ) throws -> SSHAuthenticationMethod {
        let decryptionKey = passphrase.map { Data($0.utf8) }
        switch type {
        case .ed25519:
            return .ed25519(
                username: user,
                privateKey: try .init(sshEd25519: key, decryptionKey: decryptionKey)
            )
        case .rsa:
            return .rsa(
                username: user,
                privateKey: try .init(sshRsa: key, decryptionKey: decryptionKey)
            )
        case .ecdsaP256, .ecdsaP384, .ecdsaP521:
            throw ProbeError.unreadableKeyType(type?.displayName ?? "ECDSA")
        case nil:
            throw ProbeError.unreadableKeyType("inconnu")
        }
    }

    enum ProbeError: Error, CustomStringConvertible {
        case unreadableKeyType(String)

        var description: String {
            switch self {
            case let .unreadableKeyType(name):
                "Citadel ne sait pas lire une clé \(name) : seuls Ed25519 et RSA le sont"
            }
        }
    }
}
