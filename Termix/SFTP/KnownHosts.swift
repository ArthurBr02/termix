import Foundation

/// La clé publique qu'un hôte est censé présenter, telle que la connaît OpenSSH.
///
/// La recherche est déléguée à `ssh-keygen -F` : `known_hosts` a des entrées hachées, des jokers,
/// des négations et la forme `[hôte]:port`, et réimplémenter tout ça pour trancher une question de
/// sécurité serait la mauvaise économie.
enum KnownHosts {
    static let executable = "/usr/bin/ssh-keygen"

    enum LookupError: Error, Equatable, CustomStringConvertible {
        case unknownHost(String)
        case lookupFailed(String)

        var description: String {
            switch self {
            case let .unknownHost(name):
                "la clé de « \(name) » n'est pas dans known_hosts : ouvrez d'abord une session "
                    + "terminal vers cet hôte pour l'accepter"
            case let .lookupFailed(reason):
                "lecture de known_hosts impossible : \(reason)"
            }
        }
    }

    /// Nom sous lequel OpenSSH range un hôte : la forme `[hôte]:port` dès que le port n'est pas 22.
    static func lookupName(host: String, port: Int) -> String {
        port == 22 ? host : "[\(host)]:\(port)"
    }

    /// Clés publiques d'une sortie de `ssh-keygen -F`, au format `type base64`.
    ///
    /// Les lignes `@cert-authority` et `@revoked` sont écartées : la première autorise une autorité
    /// à signer d'autres clés, ce qui n'est pas la même chose que « voici la clé de cet hôte », et
    /// la seconde désigne justement une clé à refuser.
    static func publicKeys(fromLookup output: String) -> [String] {
        output.split(separator: "\n").compactMap { line in
            let line = line.trimmingCharacters(in: .whitespaces)
            guard !line.isEmpty, !line.hasPrefix("#"), !line.hasPrefix("@") else { return nil }

            let fields = line.split(separator: " ", omittingEmptySubsequences: true)
            guard fields.count >= 3 else { return nil }
            return "\(fields[1]) \(fields[2])"
        }
    }

    static func keys(host: String, port: Int) async throws(LookupError) -> [String] {
        let name = lookupName(host: host, port: port)
        let output: ProcessRunner.Output
        do {
            output = try await ProcessRunner.run(
                executable: executable, arguments: ["-F", name], timeout: .seconds(10)
            )
        } catch {
            throw .lookupFailed(String(describing: error))
        }

        let keys = publicKeys(fromLookup: output.outputText)
        guard !keys.isEmpty else { throw .unknownHost(name) }
        return keys
    }
}
