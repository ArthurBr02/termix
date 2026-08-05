import Foundation

/// Emplacement du socket de multiplexage `ssh`, et sa mise en place.
///
/// Quiconque atteint ce socket ouvre une session sur l'hôte *sans authentification* : d'où le `0700`
/// vérifié à chaque usage, et pas seulement à la création. Un socket Unix doit par ailleurs tenir
/// dans `sockaddr_un.sun_path`, 104 octets sur macOS — ce qui exclut `~/Library/Application
/// Support/` et impose un repli quand même `~/.termix/cm` ne suffit plus.
enum ControlSocket {
    static let maximumPathLength = 100

    /// `%C` fait 40 caractères (SHA-1 hexadécimal) ; on en réserve 64 pour ne pas dépendre du
    /// condensé qu'OpenSSH choisira demain.
    static let tokenLength = 64

    /// Laissé littéral : `ssh` le développe à l'identique pour la session et pour le canal.
    static let token = "%C"

    enum SocketError: Error, Equatable, CustomStringConvertible {
        case noCandidateFits(longest: String)
        case notADirectory(String)
        case foreignOwner(String)
        case creationFailed(path: String, reason: String)

        var description: String {
            switch self {
            case let .noCandidateFits(longest):
                "aucun emplacement de socket ne tient dans la limite du système (\(longest))"
            case let .notADirectory(path):
                "« \(path) » existe et n'est pas un dossier"
            case let .foreignOwner(path):
                "« \(path) » appartient à quelqu'un d'autre"
            case let .creationFailed(path, reason):
                "création de « \(path) » impossible : \(reason)"
            }
        }
    }

    /// Une racine qui existe déjà, et les dossiers que Termix y crée — donc ceux dont il a la
    /// charge des droits. On ne vérifie ni ne corrige `/tmp` ou le dossier personnel.
    struct Candidate: Equatable, Sendable {
        var root: String
        var components: [String]

        var directory: String {
            ([root] + components).joined(separator: "/")
        }

        /// Chemin du socket, `%C` non développé.
        var socketPath: String {
            directory + "/" + token
        }

        /// Longueur qu'aura le chemin une fois `%C` développé par `ssh`.
        var expandedLength: Int {
            directory.utf8.count + 1 + tokenLength
        }

        var fits: Bool { expandedLength <= maximumPathLength }
    }

    /// Emplacements possibles, du plus souhaitable au repli.
    static func candidates(home: String, uid: uid_t) -> [Candidate] {
        [
            Candidate(root: home, components: [".termix", "cm"]),
            Candidate(root: "/tmp", components: [".termix-\(uid)", "cm"]),
        ]
    }

    /// Premier emplacement dont le chemin de socket tient. Pur : ne touche pas au disque.
    static func candidate(home: String, uid: uid_t) throws(SocketError) -> Candidate {
        let all = candidates(home: home, uid: uid)
        guard let chosen = all.first(where: \.fits) else {
            throw .noCandidateFits(longest: all.last?.socketPath ?? "")
        }
        return chosen
    }

    /// Crée le dossier au besoin, vérifie qu'il est bien à nous, et rend le `ControlPath`.
    /// Idempotent et bon marché : deux `stat` dans le cas courant, donc rejouable à chaque session.
    static func prepared(
        home: String = FileManager.default.homeDirectoryForCurrentUser.path,
        uid: uid_t = getuid()
    ) throws(SocketError) -> String {
        let candidate = try candidate(home: home, uid: uid)

        var path = candidate.root
        for component in candidate.components {
            path += "/" + component
            try secure(path, uid: uid)
        }
        return candidate.socketPath
    }

    /// Un dossier, à nous seuls.
    private static func secure(_ path: String, uid: uid_t) throws(SocketError) {
        let manager = FileManager.default

        // `attributesOfItem` ne suit pas les liens symboliques : un lien posé là se voit.
        guard let attributes = try? manager.attributesOfItem(atPath: path) else {
            do {
                try manager.createDirectory(
                    atPath: path,
                    withIntermediateDirectories: false,
                    attributes: [.posixPermissions: 0o700]
                )
            } catch {
                throw .creationFailed(path: path, reason: error.localizedDescription)
            }
            return
        }

        guard attributes[.type] as? FileAttributeType == .typeDirectory else {
            throw .notADirectory(path)
        }
        guard (attributes[.ownerAccountID] as? NSNumber)?.uint32Value == uid else {
            throw .foreignOwner(path)
        }

        // Le dossier est à nous mais s'est ouvert : on referme plutôt que d'abandonner.
        let mode = (attributes[.posixPermissions] as? NSNumber)?.uint16Value ?? 0
        if mode & 0o077 != 0 {
            AppLogger.ssh.notice("droits du dossier de sockets resserrés en 0700")
            do {
                try manager.setAttributes([.posixPermissions: 0o700], ofItemAtPath: path)
            } catch {
                throw .creationFailed(path: path, reason: error.localizedDescription)
            }
        }
    }
}
