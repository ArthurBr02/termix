import Foundation

/// Accès disque du writer, isolé pour que les tests n'approchent jamais d'un vrai `~/.ssh`.
protocol SSHFileSystem: Sendable {
    func fileExists(atPath path: String) -> Bool
    func read(atPath path: String) throws -> String
    func write(_ text: String, atPath path: String, permissions: Int) throws
    func createDirectory(atPath path: String, permissions: Int) throws
    func copy(from source: String, to destination: String) throws
}

enum SSHConfigWriterError: Error, Equatable, CustomStringConvertible {
    case render(SSHConfigRenderError)
    case backupFailed(path: String, reason: String)
    case writeFailed(path: String, reason: String)
    case readFailed(path: String, reason: String)

    var description: String {
        switch self {
        case let .render(error):
            String(describing: error)
        case let .backupFailed(path, reason):
            "impossible de sauvegarder « \(path) » avant modification : \(reason). Rien n'a été écrit."
        case let .writeFailed(path, reason):
            "impossible d'écrire « \(path) » : \(reason)"
        case let .readFailed(path, reason):
            "impossible de lire « \(path) » : \(reason)"
        }
    }
}

/// Résultat de la mise en place de la ligne `Include`.
enum SSHIncludeStatus: Equatable, Sendable {
    /// Un `Include` existant couvre déjà le fichier de Termix : rien à faire.
    case alreadyCovered(SSHConfigOrigin)
    /// Ligne ajoutée en tête, après copie horodatée du fichier d'origine.
    case added(backupPath: String)
    /// `~/.ssh/config` n'existait pas : il a été créé avec la seule ligne `Include`.
    case mainConfigCreated
}

/// Écrit la configuration SSH gérée par Termix.
///
/// **Règle non négociable n°1** : le `~/.ssh/config` de l'utilisateur n'est jamais réécrit. Termix
/// écrit exclusivement `~/.ssh/config.d/termix.conf`, et n'ajoute au plus qu'une ligne `Include` en
/// tête du fichier principal, après copie horodatée. Aucune réécriture globale, aucune
/// reformulation, aucun tri : le contenu d'origine est recopié octet pour octet sous la ligne
/// ajoutée.
actor SSHConfigWriter {
    private let fileSystem: SSHFileSystem
    private let sshDirectory: String

    init(fileSystem: SSHFileSystem = RealSSHFileSystem(), sshDirectory: String? = nil) {
        self.fileSystem = fileSystem
        self.sshDirectory = sshDirectory
            ?? FileManager.default.homeDirectoryForCurrentUser.appending(path: ".ssh").path
    }

    var managedFilePath: String {
        "\(sshDirectory)/config.d/\(SSHConfigRenderer.managedFileName)"
    }

    var mainConfigPath: String { "\(sshDirectory)/config" }

    /// Réécrit intégralement `termix.conf`. Aucun autre fichier n'est touché.
    func write(hosts: [ManagedHost], generatedAt: Date = Date()) throws(SSHConfigWriterError) {
        let contents: String
        do {
            contents = try SSHConfigRenderer.render(hosts, generatedAt: generatedAt)
        } catch {
            throw .render(error)
        }

        let directory = "\(sshDirectory)/config.d"
        do {
            // 0700 sur le dossier, 0600 sur le fichier : ssh refuse de lire une configuration
            // accessible aux autres utilisateurs.
            try fileSystem.createDirectory(atPath: directory, permissions: 0o700)
            try fileSystem.write(contents, atPath: managedFilePath, permissions: 0o600)
        } catch {
            throw .writeFailed(path: managedFilePath, reason: error.localizedDescription)
        }
    }

    /// Relit les hôtes gérés depuis `termix.conf`.
    func readManagedHosts() throws(SSHConfigWriterError) -> [ManagedHost] {
        guard fileSystem.fileExists(atPath: managedFilePath) else { return [] }
        let text: String
        do {
            text = try fileSystem.read(atPath: managedFilePath)
        } catch {
            throw .readFailed(path: managedFilePath, reason: error.localizedDescription)
        }
        // Pas de `loader` : `termix.conf` ne contient jamais d'`Include`, le renderer le refuse.
        let config = SSHConfigParser.parse(text: text, path: managedFilePath)
        return SSHConfigRenderer.hosts(from: config)
    }

    /// S'assure que `~/.ssh/config` inclut bien le fichier de Termix.
    ///
    /// À appeler **après** `write(hosts:)` : un `Include config.d/*` existant ne peut désigner
    /// `termix.conf` que s'il existe déjà sur le disque.
    @discardableResult
    func ensureIncludeLine(
        loader: SSHConfigFileLoader = FileSystemSSHConfigLoader(),
        at date: Date = Date()
    ) throws(SSHConfigWriterError) -> SSHIncludeStatus {
        let includeLine = "Include \(managedFilePath)"

        guard fileSystem.fileExists(atPath: mainConfigPath) else {
            let header = """
            # Créé par Termix : ce fichier n'existait pas.
            \(includeLine)

            """
            do {
                try fileSystem.createDirectory(atPath: sshDirectory, permissions: 0o700)
                try fileSystem.write(header, atPath: mainConfigPath, permissions: 0o600)
            } catch {
                throw .writeFailed(path: mainConfigPath, reason: error.localizedDescription)
            }
            return .mainConfigCreated
        }

        let original: String
        do {
            original = try fileSystem.read(atPath: mainConfigPath)
        } catch {
            throw .readFailed(path: mainConfigPath, reason: error.localizedDescription)
        }

        if let existing = coveringInclude(in: original, loader: loader) {
            return .alreadyCovered(existing)
        }

        // Copie horodatée avant toute modification. Si la sauvegarde échoue, on n'écrit rien :
        // mieux vaut ne pas gérer l'hôte que d'abîmer le fichier sans filet.
        let backupPath = "\(mainConfigPath).termix-backup-\(Self.stamp(date))"
        do {
            try fileSystem.copy(from: mainConfigPath, to: backupPath)
        } catch {
            throw .backupFailed(path: mainConfigPath, reason: error.localizedDescription)
        }

        // Le contenu d'origine est recopié tel quel, sous la ligne ajoutée. Rien n'est réordonné,
        // reformaté, ni normalisé — pas même les fins de ligne.
        let updated = """
        # Ajouté par Termix. Sauvegarde du fichier d'origine : \(backupPath)
        \(includeLine)

        """ + original

        do {
            try fileSystem.write(updated, atPath: mainConfigPath, permissions: 0o600)
        } catch {
            throw .writeFailed(path: mainConfigPath, reason: error.localizedDescription)
        }
        return .added(backupPath: backupPath)
    }

    /// Cherche un `Include` déjà en place qui désigne `termix.conf`.
    private func coveringInclude(in text: String, loader: SSHConfigFileLoader) -> SSHConfigOrigin? {
        let config = SSHConfigParser.parse(
            text: text, path: mainConfigPath, loader: loader, includeBase: sshDirectory
        )
        let target = managedFilePath
        return config.includes.first { $0.resolvedPaths.contains(target) }?.origin
    }

    private static func stamp(_ date: Date) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.timeZone = TimeZone.current
        formatter.dateFormat = "yyyyMMdd-HHmmss"
        return formatter.string(from: date)
    }
}

/// Accès disque réel.
struct RealSSHFileSystem: SSHFileSystem {
    func fileExists(atPath path: String) -> Bool {
        FileManager.default.fileExists(atPath: path)
    }

    func read(atPath path: String) throws -> String {
        try String(contentsOfFile: path, encoding: .utf8)
    }

    func write(_ text: String, atPath path: String, permissions: Int) throws {
        // Écriture atomique : une coupure ne doit pas laisser un ssh_config tronqué.
        try Data(text.utf8).write(to: URL(fileURLWithPath: path), options: .atomic)
        try FileManager.default.setAttributes(
            [.posixPermissions: permissions], ofItemAtPath: path
        )
    }

    func createDirectory(atPath path: String, permissions: Int) throws {
        try FileManager.default.createDirectory(
            atPath: path,
            withIntermediateDirectories: true,
            attributes: [.posixPermissions: permissions]
        )
    }

    func copy(from source: String, to destination: String) throws {
        try FileManager.default.copyItem(atPath: source, toPath: destination)
    }
}
