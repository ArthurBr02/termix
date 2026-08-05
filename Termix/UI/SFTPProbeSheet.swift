import SwiftUI

/// Feuille du spike J3 : lance `SFTPProbe` sur un hôte et montre chaque étape.
struct SFTPProbeSheet: View {
    let host: TermixHost

    @Environment(\.dismiss) private var dismiss
    @State private var report: SFTPProbe.Report?
    @State private var isRunning = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Diagnostic SFTP — \(host.name)").font(.headline)

            if let report {
                VStack(alignment: .leading, spacing: 8) {
                    ForEach(report.steps) { step in
                        HStack(alignment: .firstTextBaseline, spacing: 8) {
                            Image(systemName: step.isSuccess ? "checkmark.circle.fill" : "xmark.circle.fill")
                                .foregroundStyle(step.isSuccess ? .green : .red)
                            VStack(alignment: .leading, spacing: 1) {
                                Text(step.label)
                                Text(step.detail)
                                    .font(.caption)
                                    .foregroundStyle(.secondary)
                                    .textSelection(.enabled)
                            }
                        }
                    }
                }
                Divider()
                Text(report.verdict)
                    .font(.callout)
                    .textSelection(.enabled)
            } else if isRunning {
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("Connexion à \(host.hostName)…")
                }
            } else {
                Text("Ouvre une connexion SFTP par Citadel et liste le répertoire personnel. "
                     + "Aucune écriture. Sert à trancher le risque n°1 du plan.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }

            HStack {
                Spacer()
                Button("Fermer", role: .cancel) { dismiss() }
                Button(report == nil ? "Lancer" : "Relancer", action: probe)
                    .keyboardShortcut(.defaultAction)
                    .disabled(isRunning)
            }
        }
        .padding(18)
        .frame(width: 460, alignment: .leading)
    }

    private func probe() {
        isRunning = true
        report = nil
        Task {
            report = await SFTPProbe.run(host: host)
            isRunning = false
        }
    }
}
