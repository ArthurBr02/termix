import SwiftUI

/// Demande la passphrase d'une clé privée.
///
/// Le terminal n'en a jamais besoin — `ssh` et l'agent s'en chargent. Le SFTP, lui, lit la clé
/// lui-même, d'où cette feuille. Ce qui est saisi ne va qu'au trousseau.
struct PassphraseSheet: View {
    let request: PassphraseVault.Request
    let vault: PassphraseVault

    @Environment(\.dismiss) private var dismiss
    @State private var passphrase = ""
    @State private var remember = true

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Déverrouiller \(request.keyName)").font(.headline)
            Text("Cette clé est chiffrée. Le transfert de fichiers lit la clé lui-même, "
                 + "contrairement au terminal qui passe par l'agent SSH.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            SecureField("Passphrase", text: $passphrase)
                .textFieldStyle(.roundedBorder)
                .onSubmit(submit)

            Toggle("Retenir dans le trousseau", isOn: $remember)
                .font(.callout)

            Text(request.keyPath)
                .font(.caption2)
                .foregroundStyle(.tertiary)
                .lineLimit(1)
                .truncationMode(.head)

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) {
                    vault.cancel()
                    dismiss()
                }
                Button("Déverrouiller", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(passphrase.isEmpty)
            }
        }
        .padding(18)
        .frame(width: 400)
    }

    private func submit() {
        guard !passphrase.isEmpty else { return }
        vault.submit(passphrase, remember: remember)
        passphrase = ""
        dismiss()
    }
}
