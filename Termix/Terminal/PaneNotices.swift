import Foundation

/// Ce que Termix a à dire à propos d'un pane, sans l'écrire dans le terminal.
///
/// Une ligne injectée dans le flux casse l'affichage de ce qui tourne — un `vim` ou un `htop` se
/// retrouvent troués — et se mélange à la sortie de l'utilisateur. Les messages de l'app vivent
/// donc à côté du terminal, jamais dedans.
@MainActor
@Observable
final class PaneNotices {
    enum Kind: Equatable, Sendable {
        case info
        case success
        case warning
        case error
        case progress
    }

    /// Bouton facultatif du toast. Un cas plutôt qu'une fermeture : `Notice` reste `Equatable`,
    /// et c'est la vue qui sait à qui s'adresser.
    enum Action: Equatable, Sendable {
        case reconnectNow
        case cancelReconnect
        case cancelTransfer(UUID)
    }

    struct Notice: Identifiable, Equatable {
        let id: UUID
        var kind: Kind
        var message: String
        /// `nil` quand il n'y a rien à jauger.
        var progress: Double?
        var action: Action?
    }

    /// Un succès disparaît tout seul ; une erreur attend qu'on l'ait lue.
    private static let transientLifetime = Duration.seconds(4)

    private(set) var byCell: [UUID: [Notice]] = [:]

    subscript(cellID: UUID) -> [Notice] { byCell[cellID] ?? [] }

    @discardableResult
    func post(
        _ message: String,
        kind: Kind = .info,
        in cellID: UUID,
        progress: Double? = nil,
        action: Action? = nil
    ) -> UUID {
        let notice = Notice(
            id: UUID(), kind: kind, message: message, progress: progress, action: action
        )
        byCell[cellID, default: []].append(notice)
        scheduleDismissal(of: notice, in: cellID)
        return notice.id
    }

    /// Remplace le contenu d'un toast en place : « envoi… » devient « envoyé » sans clignoter.
    func update(
        _ id: UUID,
        in cellID: UUID,
        message: String? = nil,
        kind: Kind? = nil,
        progress: Double?? = nil,
        action: Action?? = nil
    ) {
        guard let index = byCell[cellID]?.firstIndex(where: { $0.id == id }) else { return }
        if let message { byCell[cellID]?[index].message = message }
        if let kind { byCell[cellID]?[index].kind = kind }
        if let progress { byCell[cellID]?[index].progress = progress }
        if let action { byCell[cellID]?[index].action = action }
        if let notice = byCell[cellID]?[index] { scheduleDismissal(of: notice, in: cellID) }
    }

    func dismiss(_ id: UUID, in cellID: UUID) {
        byCell[cellID]?.removeAll { $0.id == id }
    }

    func clear(_ cellID: UUID) {
        byCell[cellID] = nil
    }

    private func scheduleDismissal(of notice: Notice, in cellID: UUID) {
        guard notice.kind == .info || notice.kind == .success else { return }
        Task { [weak self] in
            try? await Task.sleep(for: Self.transientLifetime)
            // Le toast a pu être remplacé entre-temps : on ne retire que celui qu'on a vu.
            guard let self, byCell[cellID]?.contains(notice) == true else { return }
            dismiss(notice.id, in: cellID)
        }
    }
}
