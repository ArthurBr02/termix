import Foundation

/// Métadonnées propres à Termix, indexées par alias `ssh_config`.
///
/// Rien de ce qui sert à se connecter n'est ici : hostname, user, port, `IdentityFile` et
/// `ProxyJump` restent dans le `ssh_config`, jamais dupliqués. Ce fichier ne porte que ce
/// qu'OpenSSH ne sait pas exprimer.
struct HostMetadata: Codable, Equatable, Sendable {
    var colorName: String?
    var symbolName: String?
    /// Marque « production » : bordure rouge, et confirmations renforcées en J4.
    var isProduction: Bool = false
    var lastConnected: Date?
    var note: String?
}

struct HostsMetaDocument: StoredDocument {
    static let filename = "hosts-meta.json"
    static let currentSchemaVersion = 1

    var schemaVersion: Int = Self.currentSchemaVersion
    var hosts: [String: HostMetadata] = [:]
}

/// Un hôte tel que l'interface le voit : la config résolue, plus ce que Termix y ajoute.
struct SSHHost: Identifiable, Equatable, Sendable {
    var alias: String
    var resolved: ResolvedSSHHost
    var metadata: HostMetadata
    /// Vrai si l'hôte est déclaré dans `termix.conf`, donc modifiable par Termix.
    var isManaged: Bool
    /// Où il est déclaré, pour l'afficher quand Termix ne peut pas le modifier.
    var origin: SSHConfigOrigin

    var id: String { alias }

    var subtitle: String {
        var parts: [String] = []
        if let user = resolved.user { parts.append(user) }
        parts.append(resolved.effectiveHostName)
        if let port = resolved.port, port != 22 { parts.append("port \(port)") }
        return parts.joined(separator: " · ")
    }
}

/// Lit et analyse `~/.ssh/config` hors du thread principal.
///
/// `actor` : la lecture disque et l'analyse d'une configuration à `Include` multiples n'ont rien à
/// faire dans l'interface.
actor SSHConfigReader {
    private let path: String
    private let loader: SSHConfigFileLoader
    private let sshDirectory: String

    init(sshDirectory: String? = nil, loader: SSHConfigFileLoader = FileSystemSSHConfigLoader()) {
        let directory = sshDirectory
            ?? FileManager.default.homeDirectoryForCurrentUser.appending(path: ".ssh").path
        self.sshDirectory = directory
        path = "\(directory)/config"
        self.loader = loader
    }

    /// Renvoie une configuration vide si le fichier n'existe pas — cas d'une machine neuve.
    func read() -> SSHConfig {
        guard let text = loader.contents(atPath: path) else { return SSHConfig() }
        return SSHConfigParser.parse(text: text, path: path, loader: loader, includeBase: sshDirectory)
    }
}

/// Les hôtes SSH connus, fusion du `ssh_config` de l'utilisateur et des métadonnées de Termix.
@MainActor
@Observable
final class HostStore {
    private(set) var hosts: [SSHHost] = []
    private(set) var diagnostics: [SSHConfigDiagnostic] = []
    /// Dernière erreur d'écriture, à présenter à l'utilisateur.
    private(set) var lastError: String?
    /// Renseigné après un enregistrement, pour prévenir que `~/.ssh/config` a été touché.
    private(set) var lastIncludeStatus: SSHIncludeStatus?

    @ObservationIgnored private let reader: SSHConfigReader
    @ObservationIgnored private let writer: SSHConfigWriter
    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var metadata: [String: HostMetadata] = [:]
    @ObservationIgnored private let localUser: String

    init(
        reader: SSHConfigReader = SSHConfigReader(),
        writer: SSHConfigWriter = SSHConfigWriter(),
        store: JSONStore = JSONStore(),
        localUser: String = NSUserName()
    ) {
        self.reader = reader
        self.writer = writer
        self.store = store
        self.localUser = localUser
    }

    subscript(alias: String) -> SSHHost? {
        hosts.first { $0.alias == alias }
    }

    var managedHosts: [SSHHost] { hosts.filter(\.isManaged) }

    func load() async {
        do {
            metadata = try await store.load(HostsMetaDocument.self)?.hosts ?? [:]
        } catch {
            metadata = [:]
            AppLogger.ssh.error("lecture de hosts-meta.json : \(String(describing: error))")
        }

        let config = await reader.read()
        let managedPath = await writer.managedFilePath
        diagnostics = config.diagnostics

        hosts = config.declaredHosts.map { declared in
            SSHHost(
                alias: declared.alias,
                resolved: config.resolve(alias: declared.alias, localUser: localUser),
                metadata: metadata[declared.alias] ?? HostMetadata(),
                isManaged: declared.origin.path == managedPath,
                origin: declared.origin
            )
        }
    }

    // MARK: - Écriture

    /// Crée ou remplace un hôte géré par Termix, puis recharge.
    func save(_ host: ManagedHost) async {
        await mutateManagedHosts { current in
            var updated = current.filter { $0.alias.lowercased() != host.alias.lowercased() }
            updated.append(host)
            return updated.sorted { $0.alias.localizedStandardCompare($1.alias) == .orderedAscending }
        }
    }

    /// Supprime un hôte géré. Un hôte déclaré ailleurs n'est jamais touché.
    func delete(alias: String) async {
        guard self[alias]?.isManaged == true else {
            lastError = "« \(alias) » n'est pas géré par Termix : son fichier n'est pas modifié."
            return
        }
        await mutateManagedHosts { current in
            current.filter { $0.alias.lowercased() != alias.lowercased() }
        }
    }

    private func mutateManagedHosts(_ transform: ([ManagedHost]) -> [ManagedHost]) async {
        do {
            let current = try await writer.readManagedHosts()
            try await writer.write(hosts: transform(current))
            // Après l'écriture, jamais avant : un `Include config.d/*` déjà en place ne peut
            // désigner termix.conf que si le fichier existe sur le disque.
            lastIncludeStatus = try await writer.ensureIncludeLine()
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.ssh.error("écriture de termix.conf : \(String(describing: error))")
        }
        await load()
    }

    /// Version éditable d'un hôte géré ; `nil` s'il est déclaré ailleurs.
    func editableHost(alias: String) async -> ManagedHost? {
        guard let hosts = try? await writer.readManagedHosts() else { return nil }
        return hosts.first { $0.alias.lowercased() == alias.lowercased() }
    }

    // MARK: - Métadonnées

    func update(_ update: (inout HostMetadata) -> Void, for alias: String) async {
        var entry = metadata[alias] ?? HostMetadata()
        update(&entry)
        metadata[alias] = entry
        if let index = hosts.firstIndex(where: { $0.alias == alias }) {
            hosts[index].metadata = entry
        }
        await persistMetadata()
    }

    func markConnected(_ alias: String) async {
        await update({ $0.lastConnected = Date() }, for: alias)
    }

    private func persistMetadata() async {
        do {
            try await store.save(HostsMetaDocument(hosts: metadata))
        } catch {
            lastError = String(describing: error)
            AppLogger.ssh.error("écriture de hosts-meta.json : \(String(describing: error))")
        }
    }
}
