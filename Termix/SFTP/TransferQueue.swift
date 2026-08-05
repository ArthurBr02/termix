import Foundation

/// File des transferts en cours, un par fichier, avec sa progression et son annulation.
///
/// Un transfert n'est jamais silencieux : même celui qu'on a lancé par un glisser-déposer apparaît
/// ici, pour qu'on sache ce qui écrit sur le serveur.
@MainActor
@Observable
final class TransferQueue {
    enum Direction: Sendable {
        case upload
        case download
    }

    enum State: Equatable, Sendable {
        case running
        case finished
        case cancelled
        case failed(String)
    }

    @MainActor
    @Observable
    final class Transfer: Identifiable {
        let id = UUID()
        let direction: Direction
        let name: String
        let destination: String
        var progress: Double = 0
        var state: State = .running

        @ObservationIgnored
        var task: Task<Void, Never>?

        init(direction: Direction, name: String, destination: String) {
            self.direction = direction
            self.name = name
            self.destination = destination
        }
    }

    private(set) var transfers: [Transfer] = []

    var active: [Transfer] { transfers.filter { $0.state == .running } }
    var hasActivity: Bool { !active.isEmpty }

    /// Progression d'ensemble, pour un indicateur unique dans la barre du navigateur.
    var overallProgress: Double {
        let running = active
        guard !running.isEmpty else { return 0 }
        return running.reduce(0) { $0 + $1.progress } / Double(running.count)
    }

    @discardableResult
    func enqueue(
        direction: Direction,
        name: String,
        destination: String,
        work: @escaping @Sendable (@escaping @Sendable (Double) -> Void) async throws -> Void
    ) -> Transfer {
        let transfer = Transfer(direction: direction, name: name, destination: destination)
        transfers.append(transfer)

        transfer.task = Task { [weak self, weak transfer] in
            let report: @Sendable (Double) -> Void = { fraction in
                Task { @MainActor in transfer?.progress = fraction }
            }
            do {
                try await work(report)
                await MainActor.run {
                    transfer?.progress = 1
                    transfer?.state = .finished
                }
            } catch is CancellationError {
                await MainActor.run { transfer?.state = .cancelled }
            } catch {
                await MainActor.run { transfer?.state = .failed(String(describing: error)) }
                AppLogger.sftp.error("transfert : \(String(describing: error))")
            }
            _ = self
        }
        return transfer
    }

    func cancel(_ transfer: Transfer) {
        transfer.task?.cancel()
        transfer.state = .cancelled
    }

    /// Retire les transferts terminés ; ceux qui tournent restent.
    func clearCompleted() {
        transfers.removeAll { $0.state != .running }
    }

    func cancelAll() {
        for transfer in active { cancel(transfer) }
    }
}
