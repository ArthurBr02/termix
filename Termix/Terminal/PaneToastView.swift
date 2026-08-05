import SwiftUI

/// Pile de toasts d'un pane, posée au-dessus du terminal.
struct PaneToastStack: View {
    let cellID: UUID
    let state: AppState

    var body: some View {
        VStack(spacing: 6) {
            ForEach(state.notices[cellID]) { notice in
                PaneToast(notice: notice) { action in
                    switch action {
                    case .dismiss:
                        state.notices.dismiss(notice.id, in: cellID)
                    case .reconnectNow:
                        state.reconnectNow(cellID)
                        state.notices.dismiss(notice.id, in: cellID)
                    case .cancelReconnect:
                        state.cancelReconnect(cellID)
                        state.notices.dismiss(notice.id, in: cellID)
                    case let .cancelTransfer(id):
                        state.cancelTransfer(id)
                    }
                }
                .transition(.move(edge: .bottom).combined(with: .opacity))
            }
        }
        .padding(10)
        .animation(.snappy(duration: 0.2), value: state.notices[cellID])
    }
}

private struct PaneToast: View {
    enum Command {
        case dismiss
        case reconnectNow
        case cancelReconnect
        case cancelTransfer(UUID)
    }

    let notice: PaneNotices.Notice
    let perform: (Command) -> Void

    var body: some View {
        HStack(spacing: 8) {
            Image(systemName: symbol)
                .font(.system(size: 11))
                .foregroundStyle(tint)

            Text(notice.message)
                .font(.system(size: 11))
                // Une erreur est faite pour être relue et recopiée : elle ne se tronque pas à deux
                // lignes et son texte est sélectionnable.
                .lineLimit(notice.kind == .error ? 8 : 2)
                .fixedSize(horizontal: false, vertical: true)
                .textSelection(.enabled)

            if let progress = notice.progress {
                ProgressView(value: progress)
                    .frame(width: 70)
                    .controlSize(.small)
                Text(progress.formatted(.percent.precision(.fractionLength(0))))
                    .font(.system(size: 10).monospacedDigit())
                    .foregroundStyle(.secondary)
            }

            if let action = notice.action {
                Button(label(for: action)) { perform(command(for: action)) }
                    .buttonStyle(.plain)
                    .font(.system(size: 11, weight: .medium))
                    .foregroundStyle(tint)
            }

            Button {
                perform(.dismiss)
            } label: {
                Image(systemName: "xmark").font(.system(size: 9, weight: .bold))
            }
            .buttonStyle(.plain)
            .foregroundStyle(.secondary)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 7)
        // Rectangle arrondi et non capsule : une erreur sur plusieurs lignes déforme une capsule.
        .frame(maxWidth: 460, alignment: .leading)
        .background(.regularMaterial, in: .rect(cornerRadius: 12))
        .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(tint.opacity(0.35)))
        .shadow(radius: 6, y: 2)
        .contextMenu {
            Button("Copier le message") {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(notice.message, forType: .string)
            }
        }
    }

    private var symbol: String {
        switch notice.kind {
        case .info: "info.circle"
        case .success: "checkmark.circle.fill"
        case .warning: "exclamationmark.triangle.fill"
        case .error: "exclamationmark.octagon.fill"
        case .progress: "arrow.up.circle"
        }
    }

    private var tint: Color {
        switch notice.kind {
        case .info, .progress: .secondary
        case .success: .green
        case .warning: .orange
        case .error: .red
        }
    }

    private func label(for action: PaneNotices.Action) -> String {
        switch action {
        case .reconnectNow: "Reconnecter"
        case .cancelReconnect: "Annuler"
        case .cancelTransfer: "Annuler"
        }
    }

    private func command(for action: PaneNotices.Action) -> Command {
        switch action {
        case .reconnectNow: .reconnectNow
        case .cancelReconnect: .cancelReconnect
        case let .cancelTransfer(id): .cancelTransfer(id)
        }
    }
}
