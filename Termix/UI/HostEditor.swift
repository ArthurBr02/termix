import SwiftUI

/// Fiche d'hôte : création et modification d'un hôte de Termix.
struct HostEditor: View {
    /// Hôte de départ ; `nil` pour une création.
    let existing: TermixHost?
    let hosts: HostStore

    @Environment(\.dismiss) private var dismiss

    @State private var name = ""
    @State private var hostName = ""
    @State private var user = ""
    @State private var port = ""
    @State private var identityFile = ""
    @State private var proxyJumpID: UUID?
    @State private var extraOptions = ""
    @State private var isProduction = false
    @State private var note = ""
    @State private var validationError: String?

    private var isCreating: Bool { existing == nil }

    private var jumpCandidates: [TermixHost] {
        guard let existing else { return hosts.hosts }
        return hosts.possibleJumpHosts(for: existing)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(isCreating ? "Nouvel hôte" : "Modifier « \(existing?.name ?? "") »")
                .font(.headline)
                .padding(.bottom, 14)

            Form {
                Section {
                    LabeledContent("Nom") { TextField("Serveur web", text: $name) }
                    LabeledContent("Adresse") { TextField("10.0.0.1", text: $hostName) }
                    LabeledContent("Utilisateur") { TextField("deploy", text: $user) }
                    LabeledContent("Port") { TextField("22", text: $port) }
                } footer: {
                    Text("Le nom est une étiquette libre, il ne sert qu'à l'affichage.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }

                Section {
                    LabeledContent("Clé") { TextField("~/.ssh/id_ed25519", text: $identityFile) }
                    Picker("Rebond", selection: $proxyJumpID) {
                        Text("Aucun").tag(UUID?.none)
                        ForEach(jumpCandidates) { candidate in
                            Text(candidate.name).tag(UUID?.some(candidate.id))
                        }
                    }
                } header: {
                    Text("Authentification")
                } footer: {
                    Text("Le rebond passe par un autre hôte de Termix. Ceux qui créeraient une "
                         + "boucle ne sont pas proposés.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }

                Section {
                    TextField("Options ssh, une par ligne", text: $extraOptions, axis: .vertical)
                        .lineLimit(2...5)
                        .font(.system(.body, design: .monospaced))
                } header: {
                    Text("Options avancées")
                } footer: {
                    Text("Passées telles quelles à « ssh -o ». Exemple : "
                         + "ServerAliveInterval=30")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }

                Section {
                    Toggle("Hôte de production", isOn: $isProduction)
                    LabeledContent("Note") { TextField("facultatif", text: $note) }
                } footer: {
                    Text("Un hôte de production garde une bordure rouge en permanence, et exigera "
                         + "confirmation avant toute commande dangereuse.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }
            }
            .formStyle(.grouped)
            // Sans hauteur explicite, la feuille se dimensionne sur un `Form` réduit au minimum et
            // le premier bloc de champs se retrouve hors champ, à faire défiler.
            .frame(minHeight: 440)

            if let validationError {
                Label(validationError, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.orange)
                    .padding(.top, 8)
            }

            Text("Enregistré dans hosts.json, propre à Termix. Votre ~/.ssh/config n'est ni lu ni "
                 + "modifié — cet hôte n'existe pas en dehors de l'application.")
                .font(.caption2)
                .foregroundStyle(.tertiary)
                .fixedSize(horizontal: false, vertical: true)
                .padding(.top, 10)

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                Button(isCreating ? "Créer" : "Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(hostName.trimmingCharacters(in: .whitespaces).isEmpty)
            }
            .padding(.top, 14)
        }
        .padding(20)
        .frame(width: 540)
        .onAppear(perform: fill)
    }

    private func fill() {
        guard let existing else { return }
        name = existing.name
        hostName = existing.hostName
        user = existing.user ?? ""
        port = existing.port.map(String.init) ?? ""
        identityFile = existing.identityFile ?? ""
        proxyJumpID = existing.proxyJumpID
        extraOptions = existing.extraOptions.joined(separator: "\n")
        isProduction = existing.isProduction
        note = existing.note ?? ""
    }

    private func submit() {
        let trimmedHostName = hostName.trimmingCharacters(in: .whitespaces)
        let host = TermixHost(
            id: existing?.id ?? UUID(),
            name: nonEmpty(name) ?? trimmedHostName,
            hostName: trimmedHostName,
            user: nonEmpty(user),
            port: nonEmpty(port).flatMap(Int.init),
            identityFile: nonEmpty(identityFile),
            proxyJumpID: proxyJumpID,
            extraOptions: extraOptions
                .split(separator: "\n")
                .map { $0.trimmingCharacters(in: .whitespaces) }
                .filter { !$0.isEmpty },
            isProduction: isProduction,
            symbolName: existing?.symbolName,
            lastConnected: existing?.lastConnected,
            note: nonEmpty(note)
        )

        // On valide en construisant vraiment la ligne de commande : l'utilisateur doit voir son
        // erreur ici, le champ fautif sous les yeux, pas au moment où ssh refusera de démarrer.
        do {
            _ = try SSHCommandBuilder.arguments(for: host) { hosts[$0] }
        } catch {
            validationError = String(describing: error)
            return
        }

        Task { await hosts.save(host) }
        dismiss()
    }

    private func nonEmpty(_ value: String) -> String? {
        let trimmed = value.trimmingCharacters(in: .whitespaces)
        return trimmed.isEmpty ? nil : trimmed
    }
}
