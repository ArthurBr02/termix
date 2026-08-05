import Foundation

/// Une version d'un fichier, telle qu'elle était **avant** que Termix l'écrase.
struct CronHistoryEntry: Codable, Equatable, Sendable, Identifiable {
    var id: UUID
    var hostID: UUID
    var hostName: String
    var branchID: String
    var branchTitle: String
    var savedAt: Date
    /// Contenu d'origine, octet pour octet.
    var content: Data

    init(
        id: UUID = UUID(),
        hostID: UUID,
        hostName: String,
        branchID: String,
        branchTitle: String,
        savedAt: Date = Date(),
        content: Data
    ) {
        self.id = id
        self.hostID = hostID
        self.hostName = hostName
        self.branchID = branchID
        self.branchTitle = branchTitle
        self.savedAt = savedAt
        self.content = content
    }
}

struct CronHistoryDocument: StoredDocument {
    static let filename = "cron-history.json"
    /// 2 : `savedAt` passe du nombre à l'ISO-8601.
    static let currentSchemaVersion = 2

    var schemaVersion: Int = Self.currentSchemaVersion
    var entries: [CronHistoryEntry] = []
}

/// Les versions précédentes des fichiers écrits par Termix.
///
/// Aucune copie côté serveur — Termix ne sème pas de fichiers sur les machines qu'il administre.
/// Limite assumée et dite dans l'interface : restaurer un fichier de `/etc/cron.d/` suppose que le
/// ticket `sudo -n` soit **encore** valide, et que Termix soit toujours ouvert.
@MainActor
@Observable
final class CronHistoryStore {
    /// Versions gardées par fichier. Au-delà, la plus ancienne part : l'historique est un filet de
    /// sécurité immédiat, pas une archive.
    static let versionsPerBranch = 10

    private(set) var entries: [CronHistoryEntry] = []
    private(set) var lastError: String?

    @ObservationIgnored private let store: JSONStore
    @ObservationIgnored private var hasLoaded = false

    init(store: JSONStore = JSONStore()) {
        self.store = store
    }

    func load() async {
        guard !hasLoaded else { return }
        hasLoaded = true
        do {
            entries = try await store.load(CronHistoryDocument.self)?.entries ?? []
            lastError = nil
        } catch {
            entries = []
            lastError = String(describing: error)
            AppLogger.store.error("lecture de cron-history.json : \(String(describing: error))")
        }
    }

    func versions(hostID: UUID, branchID: String) -> [CronHistoryEntry] {
        entries
            .filter { $0.hostID == hostID && $0.branchID == branchID }
            .sorted { $0.savedAt > $1.savedAt }
    }

    /// Range le contenu d'avant écriture. Appelé avant l'écriture, jamais après : après, il est
    /// trop tard pour garder ce qu'on vient de remplacer.
    func record(_ entry: CronHistoryEntry) async {
        entries.append(entry)
        let surplus = versions(hostID: entry.hostID, branchID: entry.branchID)
            .dropFirst(Self.versionsPerBranch)
            .map(\.id)
        if !surplus.isEmpty {
            entries.removeAll { surplus.contains($0.id) }
        }
        await persist()
    }

    func delete(_ id: UUID) async {
        entries.removeAll { $0.id == id }
        await persist()
    }

    func snapshot() -> CronHistoryDocument { CronHistoryDocument(entries: entries) }

    func adopt(_ document: CronHistoryDocument) async {
        entries = document.entries
        await persist()
    }

    private func persist() async {
        do {
            try await store.save(CronHistoryDocument(entries: entries))
            lastError = nil
        } catch {
            lastError = String(describing: error)
            AppLogger.store.error("écriture de cron-history.json : \(String(describing: error))")
        }
    }
}
