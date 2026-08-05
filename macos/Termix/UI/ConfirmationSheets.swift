import SwiftUI

/// Demande d'avis avant qu'une commande jugée dangereuse parte sur une machine de production.
///
/// La ligne est montrée telle qu'elle a été tapée, et le motif qui a déclenché le contrôle est
/// nommé : l'utilisateur doit pouvoir juger lui-même que la détection n'est pas absurde, sinon la
/// confirmation devient un réflexe qu'on valide sans lire.
struct DangerConfirmationSheet: View {
    let pending: AppState.PendingCommand
    let confirm: () -> Void
    let cancel: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Label(pending.match.rule.name, systemImage: "exclamationmark.triangle.fill")
                .font(.headline)
                .foregroundStyle(.red)

            Text(pending.line)
                .font(.system(.body, design: .monospaced))
                .textSelection(.enabled)
                .padding(8)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(Color(nsColor: .textBackgroundColor))
                .clipShape(.rect(cornerRadius: 6))
                .overlay {
                    RoundedRectangle(cornerRadius: 6)
                        .strokeBorder(Color(nsColor: .separatorColor))
                }

            VStack(alignment: .leading, spacing: 4) {
                Text(machinesTitle).font(.callout.weight(.medium))
                ForEach(pending.machines, id: \.self) { machine in
                    Label(machine, systemImage: "server.rack")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
                Text("Motif reconnu : « \(pending.match.matched) »")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .padding(.top, 2)
            }

            HStack {
                Text("Annuler laisse la ligne au prompt.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                Spacer()
                Button("Annuler", role: .cancel, action: cancel)
                    .keyboardShortcut(.cancelAction)
                Button("Exécuter quand même", role: .destructive, action: confirm)
            }
        }
        .padding(18)
        .frame(width: 460)
    }

    private var machinesTitle: String {
        pending.machines.count > 1
            ? "Serait exécutée sur \(pending.machines.count) machines :"
            : "Serait exécutée sur :"
    }
}

/// Demande d'avis avant d'ouvrir un groupe d'écoute qui touche une machine de production.
struct BroadcastConfirmationSheet: View {
    let pending: AppState.PendingBroadcast
    let confirm: () -> Void
    let cancel: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Label("Diffusion vers un hôte de production", systemImage: "antenna.radiowaves.left.and.right")
                .font(.headline)
                .foregroundStyle(.orange)

            Text("Tout ce que vous taperez partira simultanément dans \(pending.paneCount) panes, "
                 + "dont :")
                .font(.callout)

            ForEach(pending.productionNames, id: \.self) { name in
                Label(name, systemImage: "exclamationmark.triangle.fill")
                    .font(.callout)
                    .foregroundStyle(.red)
            }

            HStack {
                Text("Échap arrête la diffusion à tout moment.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                Spacer()
                Button("Annuler", role: .cancel, action: cancel)
                    .keyboardShortcut(.cancelAction)
                Button("Diffuser", action: confirm)
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(18)
        .frame(width: 420)
    }
}
