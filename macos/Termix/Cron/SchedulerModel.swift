import Foundation

/// État de la fenêtre des tâches planifiées d'un hôte.
///
/// Une fenêtre par hôte : trois panes vers la même machine partagent le même état d'édition, donc
/// aucun conflit interne, et le terminal reste utilisable à côté.
@MainActor
@Observable
final class SchedulerModel {
    let host: TermixHost
    @ObservationIgnored private let service: CronService
    @ObservationIgnored private let history: CronHistoryStore

    init(host: TermixHost, service: CronService, history: CronHistoryStore) {
        self.host = host
        self.service = service
        self.history = history
    }

    /// Ce que la fenêtre affiche à droite.
    enum Selection: Equatable, Hashable {
        case branch(CronBranch)
        case timers
    }

    private(set) var capabilities: CronCapabilities?
    private(set) var branches: [CronBranch] = []
    private(set) var timers: [SystemdTimer] = []
    private(set) var document: CrontabDocument?
    private(set) var isLoading = false
    /// Dernière lecture réussie. Affichée quand la session est tombée : les données restent à
    /// l'écran, mais on dit de quand elles datent plutôt que de les faire passer pour fraîches.
    private(set) var loadedAt: Date?
    /// Vrai quand le canal ne répond plus : tout passe en lecture seule, rien n'est masqué.
    private(set) var isOffline = false
    private(set) var error: String?
    private(set) var notice: String?

    var selection: Selection? {
        didSet { if selection != oldValue { Task { await loadSelection() } } }
    }

    /// Fuseau de la machine distante — jamais celui du Mac.
    var timeZone: TimeZone { capabilities?.timeZone ?? .gmt }

    var timeZoneLabel: String { capabilities?.timeZoneLabel ?? "fuseau inconnu" }

    /// Une branche root sans ticket sudo reste visible, mais verrouillée avec son motif.
    func lockReason(for branch: CronBranch) -> String? {
        guard branch.requiresRoot else { return nil }
        guard capabilities?.canSudo != true else { return nil }
        return "Lecture seule : aucun ticket sudo valide sur cet hôte."
    }

    var isSelectionEditable: Bool {
        guard !isOffline, case let .branch(branch) = selection else { return false }
        return lockReason(for: branch) == nil
    }

    // MARK: - Chargement

    func load() async {
        isLoading = true
        defer { isLoading = false }
        do {
            let probed = try await service.capabilities(refresh: true)
            capabilities = probed
            branches = try await service.branches()
            isOffline = false
            error = nil
            if selection == nil {
                selection = branches.first.map(Selection.branch) ?? (probed.hasSystemd ? .timers : nil)
            } else {
                await loadSelection()
            }
        } catch {
            isOffline = true
            self.error = String(describing: error)
        }
    }

    private func loadSelection() async {
        guard let selection else { return }
        isLoading = true
        defer { isLoading = false }
        do {
            switch selection {
            case let .branch(branch):
                document = try await service.read(branch)
                timers = []
            case .timers:
                timers = try await service.timers()
                document = nil
            }
            loadedAt = Date()
            isOffline = false
            error = nil
        } catch {
            // Les données déjà affichées restent : elles sont datées, pas fausses.
            isOffline = true
            self.error = String(describing: error)
        }
    }

    // MARK: - Écriture

    /// Applique un contenu complet à la branche affichée.
    ///
    /// Le contenu d'avant est rangé dans l'historique **avant** l'écriture : après, il est trop
    /// tard pour garder ce qu'on vient de remplacer.
    func write(_ data: Data) async {
        guard case let .branch(branch) = selection, let document else { return }
        isLoading = true
        defer { isLoading = false }

        await history.record(CronHistoryEntry(
            hostID: host.id,
            hostName: host.name,
            branchID: branch.id,
            branchTitle: branch.title,
            content: document.rendered
        ))

        do {
            try await service.write(branch, data: data, expecting: document.sha256)
            notice = "Enregistré sur \(host.name)."
            error = nil
        } catch {
            self.error = String(describing: error)
        }
        await loadSelection()
    }

    func patch(rowID: Int, with text: String) async {
        guard let data = document?.patched(rowID, with: text) else { return }
        await write(data)
    }

    func append(_ line: String) async {
        guard let data = document?.appending(line) else { return }
        await write(data)
    }

    func remove(rowID: Int) async {
        guard let data = document?.removing(rowID) else { return }
        await write(data)
    }

    func restore(_ entry: CronHistoryEntry) async {
        await write(entry.content)
    }

    func versions() -> [CronHistoryEntry] {
        guard case let .branch(branch) = selection else { return [] }
        return history.versions(hostID: host.id, branchID: branch.id)
    }

    // MARK: - Timers

    func perform(_ action: CronService.TimerAction, on unit: String) async {
        do {
            try await service.perform(action, on: unit)
            notice = "\(action.label) : \(unit)"
            timers = try await service.timers()
        } catch {
            self.error = String(describing: error)
        }
    }

    func unitDefinition(of unit: String) async -> String {
        (try? await service.unitDefinition(of: unit)) ?? ""
    }

    func dismissNotice() {
        notice = nil
        error = nil
    }

    // MARK: - Prochaines exécutions

    /// Les cinq prochaines exécutions d'une entrée, dans le fuseau de la machine.
    func nextOccurrences(of schedule: String, count: Int = 5) -> [Date] {
        guard let expression = try? CronExpression.parse(schedule) else { return [] }
        return expression.next(after: Date(), in: timeZone, count: count)
    }

    func formatted(_ date: Date) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "fr_FR")
        formatter.timeZone = timeZone
        formatter.dateFormat = "EEE d MMM, HH:mm"
        return formatter.string(from: date)
    }
}
