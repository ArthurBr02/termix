import Foundation

/// Emplacement du socket de multiplexage `ssh`, et sa mise en place.
///
/// Deux contraintes dures se rencontrent ici.
///
/// **Sécurité** — quiconque atteint ce socket ouvre une session sur l'hôte *sans authentification* :
/// pas de clé, pas de 2FA, rien. Le dossier est donc en `0700`, sans exception, et c'est vérifié à
/// chaque usage plutôt qu'à la seule création — un dossier créé correctement hier peut avoir été
/// ouvert depuis, et le repli vit dans `/tmp`, que tout le monde peut écrire.
///
/// **Longueur** — un socket Unix doit tenir dans `sockaddr_un.sun_path`, 104 octets sur macOS, fin
/// de chaîne comprise. `%C` en consomme à lui seul plusieurs dizaines. Un chemin sous
/// `~/Library/Application Support/Termix/` ne tiendrait pas pour tout le monde ; d'où `~/.termix/cm`
/// et son repli `/tmp/.termix-<uid>/cm` pour les noms d'utilisateur longs.
///
/// La partie calcul de chemin est pure et testable ; seule `prepared` touche le disque.
enum ControlSocket {
    /// Marge sous les 104 octets de `sun_path`, pour ne pas jouer avec le dernier octet.
    static let maximumPathLength = 100

    /// `%C` est le condensé de `%l%h%p%r`, rendu en hexadécimal : 40 caractères avec le SHA-1
    /// qu'utilise OpenSSH aujourd'hui. On en réserve 64, pour qu'un passage à un condensé plus long
    /// ne fasse pas dépasser `sun_path` en silence chez l'utilisateur plutôt qu'ici.
    static let tokenLength = 64

    /// Laissé littéral dans `ControlPath` : c'est `ssh` qui le développe, à l'identique pour la
    /// session et pour le canal de contrôle. Termix n'a donc pas à recalculer ce condensé.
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

    /// Un emplacement possible : une racine qui existe déjà, et les dossiers que Termix y crée.
    ///
    /// La distinction compte pour la sécurité : les composants créés par Termix sont ceux dont il
    /// doit garantir les droits. On ne va pas vérifier ni corriger `/tmp` ou le dossier personnel.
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

    /// Crée le dossier s'il le faut, s'assure qu'il est bien à nous et fermé, et rend le
    /// `ControlPath` à passer à `ssh`.
    ///
    /// Idempotent, et volontairement bon marché : deux `stat` et rien de plus dans le cas courant,
    /// ce qui permet de le rejouer à chaque ouverture de session au lieu de faire confiance à un
    /// état mémorisé au lancement.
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

        // `attributesOfItem` ne suit pas les liens symboliques : un lien posé là par un tiers se
        // voit comme un lien, pas comme le dossier qu'il désigne.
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

        // Le dossier est bien le nôtre mais s'est ouvert : on le referme au lieu d'abandonner —
        // refuser laisserait l'utilisateur sans multiplexage sans qu'il puisse rien y faire.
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
