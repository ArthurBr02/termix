import SwiftUI

/// Fiche d'hôte : création et modification d'un hôte géré par Termix.
struct HostEditor: View {
    /// Hôte de départ ; `nil` pour une création.
    let existing: ManagedHost?
    let hosts: HostStore

    @Environment(\.dismiss) private var dismiss

    @State private var alias = ""
    @State private var hostName = ""
    @State private var user = ""
    @State private var port = ""
    @State private var identityFile = ""
    @State private var proxyJump = ""
    @State private var isProduction = false
    @State private var validationError: String?

    private var isCreating: Bool { existing == nil }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(isCreating ? "Nouvel hôte" : "Modifier « \(existing?.alias ?? "") »")
                .font(.headline)
                .padding(.bottom, 14)

            Form {
                Section {
                    LabeledContent("Alias") {
                        TextField("prod-web", text: $alias)
                            .disabled(!isCreating)
                    }
                    LabeledContent("Hôte") { TextField("10.0.0.1", text: $hostName) }
                    LabeledContent("Utilisateur") { TextField("deploy", text: $user) }
                    LabeledContent("Port") { TextField("22", text: $port) }
                } footer: {
                    Text(isCreating
                         ? "L'alias est le nom que vous taperez : « ssh prod-web »."
                         : "L'alias ne se renomme pas : supprimez et recréez l'hôte.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }

                Section("Authentification") {
                    LabeledContent("Clé") { TextField("~/.ssh/id_ed25519", text: $identityFile) }
                    LabeledContent("Rebond") { TextField("bastion", text: $proxyJump) }
                }

                Section {
                    Toggle("Hôte de production", isOn: $isProduction)
                } footer: {
                    Text("Bordure rouge en permanence, et confirmation avant toute commande "
                         + "dangereuse. Ce réglage est propre à Termix, il n'est pas écrit dans "
                         + "votre ssh_config.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }
            }
            .formStyle(.grouped)
            // Sans hauteur explicite, la feuille se dimensionne sur un `Form` réduit au minimum et
            // le premier bloc de champs se retrouve hors champ, à faire défiler.
            .frame(minHeight: 400)

            if let validationError {
                Label(validationError, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.orange)
                    .padding(.top, 8)
            }

            Text("Écrit dans ~/.ssh/config.d/termix.conf. Votre ~/.ssh/config n'est jamais réécrit.")
                .font(.caption2)
                .foregroundStyle(.tertiary)
                .padding(.top, 10)

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                Button(isCreating ? "Créer" : "Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(alias.trimmingCharacters(in: .whitespaces).isEmpty)
            }
            .padding(.top, 14)
        }
        .padding(20)
        .frame(width: 520)
        .onAppear(perform: fill)
    }

    private func fill() {
        guard let existing else { return }
        alias = existing.alias
        hostName = existing.hostName ?? ""
        user = existing.user ?? ""
        port = existing.port.map(String.init) ?? ""
        identityFile = existing.identityFiles.first ?? ""
        proxyJump = existing.proxyJump ?? ""
        isProduction = hosts[existing.alias]?.metadata.isProduction ?? false
    }

    private func submit() {
        let trimmedAlias = alias.trimmingCharacters(in: .whitespaces)
        let host = ManagedHost(
            alias: trimmedAlias,
            hostName: nonEmpty(hostName),
            user: nonEmpty(user),
            port: nonEmpty(port).flatMap(Int.init),
            identityFiles: [nonEmpty(identityFile)].compactMap(\.self),
            proxyJump: nonEmpty(proxyJump),
            extraOptions: existing?.extraOptions ?? []
        )

        // On valide ici plutôt qu'au moment d'écrire : l'utilisateur doit voir son erreur dans la
        // fiche, avec le champ fautif sous les yeux.
        do {
            _ = try SSHConfigRenderer.render([host])
        } catch {
            validationError = String(describing: error)
            return
        }

        Task {
            await hosts.save(host)
            await hosts.update({ $0.isProduction = isProduction }, for: trimmedAlias)
        }
        dismiss()
    }

    private func nonEmpty(_ value: String) -> String? {
        let trimmed = value.trimmingCharacters(in: .whitespaces)
        return trimmed.isEmpty ? nil : trimmed
    }
}
