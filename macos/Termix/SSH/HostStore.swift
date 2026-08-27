import Foundation

/// Les hôtes SSH de Termix.
///
/// Magasin autonome, sans aucun lien avec `~/.ssh/config` : Termix ne lit ni n'écrit ce fichier.
/// Tout vit dans `hosts.json`, au même endroit et au même format que les dispositions.
@MainActor
@Observable
final class HostStore {
    private(set) var hosts: [TermixHost] = []
    /// Dernière erreur de lecture ou d'écriture, à présenter à l'utilisateur.
    private(set) var lastError: String?

    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    subscript(id: UUID) -> TermixHost? {
        hosts.first { $0.id == id }
    }

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage, et une
    /// seule doit réellement lire le disque.
    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            hosts = try await store.load(HostsDocument.self)?.hosts ?? []
            lastError = nil
        } catch {
            // Un fichier illisible ne doit pas empêcher l'app de servir de terminal : on signale,
            // et surtout on ne réécrit jamais par-dessus.
            hosts = []
            lastError = String(describing: error)
            AppLogger.ssh.error("lecture de hosts.json : \(String(describing: error))")
        }
    }

    /// Crée ou remplace un hôte, puis enregistre.
    func save(_ host: TermixHost) async {
        var host = host
        host.category = Self.normalized(host.category)
        let previous = self[host.id]
        if let index = hosts.firstIndex(where: { $0.id == host.id }) {
            hosts[index] = host
        } else {
            hosts.append(host)
        }
        sort()
        await persist()

        // Les sessions ouvertes tombent et se rouvrent d'elles-mêmes, avec les nouvelles options.
        let needsFreshMaster = previous.map {
            SSHCommandBuilder.requiresFreshControlMaster(from: $0, to: host) { self[$0] }
        }
        if needsFreshMaster == true {
            await controlChannel(for: host.id)?.disconnect()
        }
    }

    func delete(_ id: UUID) async {
        hosts.removeAll { $0.id == id }
        // Un rebond qui pointait vers l'hôte supprimé rendrait ses hôtes injoignables avec une
        // erreur obscure ; on préfère le retirer et le dire dans la fiche.
        for index in hosts.indices where hosts[index].proxyJumpID == id {
            hosts[index].proxyJumpID = nil
        }
        await persist()
    }

    func markConnected(_ id: UUID) async {
        guard let index = hosts.firstIndex(where: { $0.id == id }) else { return }
        hosts[index].lastConnected = Date()
        await persist()
    }

    func setProduction(_ isProduction: Bool, for id: UUID) async {
        guard let index = hosts.firstIndex(where: { $0.id == id }) else { return }
        hosts[index].isProduction = isProduction
        await persist()
    }

    // MARK: - Catégories

    /// Rien ne déclare une catégorie : elle naît et meurt avec les hôtes qui la portent.
    var categories: [String] {
        var seen: Set<String> = []
        return hosts
            .compactMap(\.category)
            .filter { !$0.isEmpty && seen.insert($0).inserted }
            .sorted { $0.localizedStandardCompare($1) == .orderedAscending }
    }

    func hosts(in category: String?) -> [TermixHost] {
        hosts.filter { $0.category == category }
    }

    func setCategory(_ category: String?, for id: UUID) async {
        guard let index = hosts.firstIndex(where: { $0.id == id }) else { return }
        hosts[index].category = Self.normalized(category)
        await persist()
    }

    func rename(category: String, to newName: String) async {
        guard let target = Self.normalized(newName), target != category else { return }
        var changed = false
        for index in hosts.indices where hosts[index].category == category {
            hosts[index].category = target
            changed = true
        }
        if changed { await persist() }
    }

    /// Défait le groupe sans toucher à ses hôtes : ils retombent parmi les sans-catégorie.
    func clearCategory(_ category: String) async {
        var changed = false
        for index in hosts.indices where hosts[index].category == category {
            hosts[index].category = nil
            changed = true
        }
        if changed { await persist() }
    }

    private static func normalized(_ category: String?) -> String? {
        guard let trimmed = category?.trimmed, !trimmed.isEmpty else { return nil }
        return trimmed
    }

    /// Hôtes pouvant servir de rebond à `host` : tous les autres, moins ceux qui créeraient un
    /// cycle en passant par lui.
    func possibleJumpHosts(for host: TermixHost) -> [TermixHost] {
        hosts.filter { candidate in
            candidate.id != host.id && !chain(from: candidate.id).contains(host.id)
        }
    }

    private func chain(from start: UUID) -> Set<UUID> {
        var visited: Set<UUID> = []
        var next: UUID? = start
        while let identifier = next, visited.insert(identifier).inserted {
            next = self[identifier]?.proxyJumpID
        }
        return visited
    }

    /// Prépare une session vers un hôte, ou explique pourquoi elle est impossible.
    func target(
        for id: UUID, initialDirectory: String? = nil
    ) -> Result<SSHTarget, SSHCommandBuilder.BuildError> {
        guard let host = self[id] else { return .failure(.unknownHost) }
        do {
            let arguments = try SSHCommandBuilder.arguments(
                for: host, initialDirectory: initialDirectory, controlPath: controlPath()
            ) { self[$0] }
            return .success(SSHTarget(hostID: id, displayName: host.name, arguments: arguments))
        } catch {
            return .failure(error)
        }
    }

    // MARK: - Canal de contrôle

    /// Pourquoi le multiplexage est indisponible, s'il l'est. Les sessions s'ouvrent quand même,
    /// mais le canal de contrôle ne pourra rien faire — autant que ça se voie.
    private(set) var multiplexingError: String?

    /// Canal de contrôle vers un hôte : `nil` si la fiche est invalide ou le socket indisponible.
    ///
    /// Le canal ne se connecte pas de lui-même. Sans session ouverte vers cet hôte, ses commandes
    /// répondront `unavailable`, ce qui est le comportement voulu.
    func controlChannel(for id: UUID) -> ControlChannel? {
        guard let host = self[id], let path = controlPath(),
              let endpoint = try? SSHCommandBuilder.controlEndpoint(for: host, controlPath: path)
        else { return nil }
        return ControlChannel(endpoint: endpoint)
    }

    /// Service de tâches planifiées, sur le même canal de contrôle que le reste.
    func cronService(for id: UUID) -> CronService? {
        guard let channel = controlChannel(for: id) else { return nil }
        return CronService(channel: channel)
    }

    /// Service SFTP vers un hôte, greffé sur la session du terminal.
    func sftpService(for id: UUID) -> SFTPService? {
        guard let host = self[id], let path = controlPath() else { return nil }
        return try? SFTPService(host: host, controlPath: path)
    }

    /// `ControlPath` à passer à `ssh`, dossier créé et vérifié.
    ///
    /// Recalculé à chaque ouverture de session plutôt que mémorisé au lancement : deux `stat`, et
    /// le dossier a pu être déplacé ou rouvert depuis. Un échec ne bloque pas la connexion — on
    /// perd le multiplexage, pas le terminal.
    private func controlPath() -> String? {
        do {
            let path = try ControlSocket.prepared()
            multiplexingError = nil
            return path
        } catch {
            multiplexingError = "canal de contrôle indisponible : \(error)"
            AppLogger.ssh.error("socket de contrôle : \(String(describing: error))")
            return nil
        }
    }

    func snapshot() -> HostsDocument { HostsDocument(hosts: hosts) }

    func adopt(_ document: HostsDocument) async {
        hosts = document.hosts.map {
            var host = $0
            host.category = Self.normalized(host.category)
            return host
        }
        sort()
        await persist()
    }

    private func sort() {
        hosts.sort { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    private func persist() async {
        do {
            try await store.save(HostsDocument(hosts: hosts))
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.ssh.error("écriture de hosts.json : \(String(describing: error))")
        }
    }
}
