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
        if let index = hosts.firstIndex(where: { $0.id == host.id }) {
            hosts[index] = host
        } else {
            hosts.append(host)
        }
        sort()
        await persist()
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
                for: host, initialDirectory: initialDirectory
            ) { self[$0] }
            return .success(SSHTarget(hostID: id, displayName: host.name, arguments: arguments))
        } catch {
            return .failure(error)
        }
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
