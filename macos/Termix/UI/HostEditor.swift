import SwiftUI

/// Fiche d'hôte : un serveur auquel se connecter.
///
/// Volontairement courte. Un hôte Termix n'est pas une entrée de `ssh_config` : quatre champs
/// suffisent à joindre une machine, et tout ce qui ne sert qu'occasionnellement — rebond, options
/// `ssh` brutes — reste replié.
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
    @State private var forwardAgent = true
    @State private var isProduction = false
    @State private var note = ""
    @State private var category = ""
    @State private var showsAdvanced = false
    @State private var validationError: String?

    private var isCreating: Bool { existing == nil }

    private var jumpCandidates: [TermixHost] {
        guard let existing else { return hosts.hosts }
        return hosts.possibleJumpHosts(for: existing)
    }

    /// Vrai si des réglages avancés sont déjà renseignés : inutile de les cacher à l'ouverture.
    private var hasAdvancedSettings: Bool {
        proxyJumpID != nil || !extraOptions.isEmpty || !identityFile.isEmpty || !forwardAgent
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(isCreating ? "Nouveau serveur" : "Modifier « \(existing?.name ?? "") »")
                .font(.headline)
                .padding(.bottom, 14)

            Form {
                Section {
                    TextField("Nom", text: $name, prompt: Text("Serveur web"))
                    TextField("Adresse", text: $hostName, prompt: Text("192.168.1.10 ou web.example.com"))
                    TextField("Utilisateur", text: $user, prompt: Text("root"))
                    TextField("Port", text: $port, prompt: Text("22"))
                    LabeledContent("Catégorie") {
                        HStack(spacing: 6) {
                            TextField("Catégorie", text: $category, prompt: Text("aucune"))
                                .labelsHidden()
                            if !hosts.categories.isEmpty {
                                Menu {
                                    Button("Aucune") { category = "" }
                                    Divider()
                                    ForEach(hosts.categories, id: \.self) { existing in
                                        Button(existing) { category = existing }
                                    }
                                } label: {
                                    Image(systemName: "chevron.down")
                                }
                                .menuStyle(.borderlessButton)
                                .menuIndicator(.hidden)
                                .fixedSize()
                                .help("Catégories existantes")
                            }
                        }
                    }
                }

                Section {
                    Toggle("Serveur de production", isOn: $isProduction)
                } footer: {
                    Text("Bordure rouge en permanence, et confirmation avant toute commande "
                         + "dangereuse.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }

                Section {
                    DisclosureGroup("Réglages avancés", isExpanded: $showsAdvanced) {
                        TextField(
                            "Clé SSH", text: $identityFile,
                            prompt: Text("par défaut : vos clés habituelles")
                        )
                        Picker("Rebond", selection: $proxyJumpID) {
                            Text("Aucun").tag(UUID?.none)
                            ForEach(jumpCandidates) { candidate in
                                Text(candidate.name).tag(UUID?.some(candidate.id))
                            }
                        }
                        Toggle("Transférer l'agent SSH", isOn: $forwardAgent)
                        Text("Les clés de votre agent local servent aussi depuis ce serveur, "
                             + "pour rebondir vers un autre. À décocher sur une machine dont vous "
                             + "n'avez pas le contrôle.")
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        TextField(
                            "Options ssh", text: $extraOptions,
                            prompt: Text("ServerAliveInterval=30"), axis: .vertical
                        )
                        .lineLimit(1...4)
                        .font(.system(.body, design: .monospaced))
                        TextField("Note", text: $note, prompt: Text("facultatif"))
                    }
                }
            }
            .formStyle(.grouped)
            // Sans hauteur explicite, la feuille se dimensionne sur un `Form` réduit au minimum et
            // le premier bloc de champs se retrouve hors champ, à faire défiler.
            .frame(minHeight: showsAdvanced ? 490 : 260)

            if let validationError {
                Label(validationError, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.orange)
                    .padding(.top, 8)
            }

            Text("Enregistré dans hosts.json. Votre ~/.ssh/config n'est ni lu ni modifié.")
                .font(.caption2)
                .foregroundStyle(.tertiary)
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
        .frame(width: 460)
        .animation(.easeOut(duration: 0.15), value: showsAdvanced)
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
        forwardAgent = existing.forwardAgent
        isProduction = existing.isProduction
        note = existing.note ?? ""
        category = existing.category ?? ""
        showsAdvanced = hasAdvancedSettings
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
            forwardAgent: forwardAgent,
            isProduction: isProduction,
            symbolName: existing?.symbolName,
            lastConnected: existing?.lastConnected,
            note: nonEmpty(note),
            category: nonEmpty(category)
        )

        // On valide en construisant vraiment la ligne de commande : l'utilisateur doit voir son
        // erreur ici, le champ fautif sous les yeux, pas au moment où ssh refusera de démarrer.
        do {
            _ = try SSHCommandBuilder.arguments(for: host) { hosts[$0] }
        } catch {
            validationError = String(describing: error)
            // Une erreur sur un réglage replié serait incompréhensible : on déplie.
            if !showsAdvanced, hasAdvancedSettings { showsAdvanced = true }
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
