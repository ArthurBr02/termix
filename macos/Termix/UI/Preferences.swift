import SwiftUI

/// Réglages de l'application.
struct PreferencesView: View {
    let preferences: PreferencesStore
    let hosts: HostStore
    let transfer: ConfigTransfer

    var body: some View {
        TabView {
            KeyboardSettings(preferences: preferences)
                .tabItem { Label("Clavier", systemImage: "keyboard") }
            DangerRulesSettings(preferences: preferences)
                .tabItem { Label("Sécurité", systemImage: "exclamationmark.shield") }
            HostCategoriesSettings(hosts: hosts)
                .tabItem { Label("Catégories", systemImage: "folder") }
            DataSettings(transfer: transfer)
                .tabItem { Label("Données", systemImage: "externaldrive") }
        }
        .frame(width: 560, height: 420)
        .task {
            await preferences.load()
            await hosts.load()
        }
    }
}

/// Ce que le terminal fait des touches mortes de macOS.
struct KeyboardSettings: View {
    let preferences: PreferencesStore

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Toggle("Utiliser Option comme touche Meta", isOn: Binding(
                get: { preferences.optionAsMeta },
                set: { value in Task { await preferences.setOptionAsMeta(value) } }
            ))

            Text("Activé, ⌥ préfixe la frappe d'un ESC : c'est ce qu'attendent les raccourcis Alt "
                 + "de readline, de tmux et d'Emacs.\n\n"
                 + "Désactivé, la touche revient à macOS, qui compose alors les caractères de la "
                 + "disposition clavier — ⌥⇧L pour « | », ⌥N pour « ~ » sur un clavier français.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            Text("Le réglage vaut pour les terminaux déjà ouverts.")
                .font(.caption)
                .foregroundStyle(.secondary)

            Spacer(minLength: 0)
        }
        .padding(16)
    }
}

/// Les catégories d'hôtes. Rien ne s'y crée : une catégorie naît en rangeant un hôte, depuis sa
/// fiche ou son menu contextuel.
struct HostCategoriesSettings: View {
    let hosts: HostStore

    @State private var renaming: CategoryTarget?
    @State private var dissolving: String?
    @State private var name = ""
    @State private var selection: String?

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Une catégorie n'existe qu'à travers les hôtes qui la portent : elle apparaît "
                 + "quand vous en rangez un, et disparaît quand le dernier la quitte.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            List(selection: $selection) {
                ForEach(hosts.categories, id: \.self) { category in
                    HStack {
                        Image(systemName: "folder")
                            .foregroundStyle(.secondary)
                            .frame(width: 16)
                        Text(category)
                        Spacer(minLength: 8)
                        Text("\(hosts.hosts(in: category).count) hôte(s)")
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    .tag(category)
                    .contextMenu {
                        Button("Renommer…") { startRename(category) }
                        Button("Dissoudre", role: .destructive) { dissolving = category }
                    }
                }
                if hosts.categories.isEmpty {
                    Text("Aucune catégorie.")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
            }

            HStack {
                Button("Renommer…") { if let selection { startRename(selection) } }
                    .disabled(selection == nil)
                Button("Dissoudre") { dissolving = selection }
                    .disabled(selection == nil)
                Spacer()
                Text("\(hosts.hosts(in: nil).count) hôte(s) sans catégorie")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
        }
        .padding(16)
        .sheet(item: $renaming) { target in
            NameSheet(title: "Renommer la catégorie", name: $name) { newName in
                Task { await hosts.rename(category: target.name, to: newName) }
                selection = newName.trimmed.isEmpty ? nil : newName.trimmed
            }
        }
        .confirmationDialog(
            "Dissoudre « \(dissolving ?? "") » ?",
            isPresented: .init(get: { dissolving != nil }, set: { if !$0 { dissolving = nil } }),
            presenting: dissolving
        ) { category in
            Button("Dissoudre", role: .destructive) {
                Task { await hosts.clearCategory(category) }
                selection = nil
            }
        } message: { category in
            Text("Les \(hosts.hosts(in: category).count) hôte(s) du groupe passent dans "
                 + "« Sans catégorie ». Aucune fiche n'est supprimée.")
        }
    }

    private func startRename(_ category: String) {
        name = category
        renaming = CategoryTarget(name: category)
    }
}

/// Export et import de la configuration, et où elle est rangée.
struct DataSettings: View {
    let transfer: ConfigTransfer

    @State private var pending: PendingImport?

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Un export rassemble hôtes, snippets, dispositions, workspaces, préférences et "
                 + "historique cron dans un seul fichier JSON. Le même fichier se relit sur macOS "
                 + "comme sur Linux.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack {
                Button("Exporter la configuration…") { ConfigPanels.exportPanel(transfer) }
                Button("Importer une configuration…") {
                    guard let archive = ConfigPanels.pickArchive() else { return }
                    Task {
                        pending = PendingImport(archive: archive, current: await transfer.current())
                    }
                }
            }

            if let error = transfer.lastError {
                Label(error, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.orange)
                    .fixedSize(horizontal: false, vertical: true)
            }

            Divider()

            VStack(alignment: .leading, spacing: 6) {
                Text("Dossier de configuration").font(.callout.weight(.medium))
                Text(ConfigTransfer.directory.path(percentEncoded: false))
                    .font(.caption.monospaced())
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
                    .fixedSize(horizontal: false, vertical: true)
                Button("Révéler dans le Finder") {
                    NSWorkspace.shared.activateFileViewerSelecting([ConfigTransfer.directory])
                }
                .controlSize(.small)
            }

            Spacer(minLength: 0)
        }
        .padding(16)
        .sheet(item: $pending) { pending in
            ConfigImportSheet(
                archive: pending.archive,
                current: pending.current,
                transfer: transfer,
                liveHostIDs: nil
            )
        }
    }
}

/// Les motifs qui déclenchent une confirmation sur un hôte de production.
struct DangerRulesSettings: View {
    let preferences: PreferencesStore

    @State private var editing: DangerRule?
    @State private var isCreating = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Une commande validée sur un hôte marqué production est comparée à ces motifs. "
                 + "Ailleurs, rien n'est contrôlé.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            List {
                ForEach(preferences.dangerRules) { rule in
                    HStack(spacing: 10) {
                        Toggle("", isOn: Binding(
                            get: { rule.isEnabled },
                            set: { value in
                                Task { await preferences.setEnabled(value, for: rule.id) }
                            }
                        ))
                        .labelsHidden()

                        VStack(alignment: .leading, spacing: 1) {
                            Text(rule.name)
                                .lineLimit(nil)
                                .fixedSize(horizontal: false, vertical: true)
                            Text(rule.pattern)
                                .font(.caption2.monospaced())
                                .foregroundStyle(.secondary)
                                .lineLimit(nil)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                        Spacer(minLength: 0)
                        if rule.isBuiltIn {
                            Text("LIVRÉ")
                                .font(.system(size: 8, weight: .bold))
                                .foregroundStyle(.secondary)
                        }
                    }
                    .contextMenu {
                        Button("Modifier…") { editing = rule }
                        if !rule.isBuiltIn {
                            Button("Supprimer", role: .destructive) {
                                Task { await preferences.delete(rule.id) }
                            }
                        }
                    }
                }
            }

            HStack {
                Button("Nouveau motif…") { isCreating = true }
                Spacer()
                Button("Rétablir les motifs livrés") {
                    Task { await preferences.restoreBuiltInRules() }
                }
            }
        }
        .padding(16)
        .sheet(item: $editing) { rule in
            DangerRuleEditor(existing: rule, preferences: preferences)
        }
        .sheet(isPresented: $isCreating) {
            DangerRuleEditor(existing: nil, preferences: preferences)
        }
    }
}

/// Édition d'un motif, avec essai sur une ligne de commande.
struct DangerRuleEditor: View {
    let existing: DangerRule?
    let preferences: PreferencesStore

    @Environment(\.dismiss) private var dismiss

    @State private var name = ""
    @State private var pattern = ""
    @State private var sample = ""

    /// Le motif est éprouvé sur place : une expression régulière écrite à l'aveugle protège de
    /// travers, et on ne s'en apercevrait que le jour où elle devait servir.
    private var patternError: String? {
        guard !pattern.isEmpty else { return nil }
        do {
            try DangerGuard.validate(pattern: pattern)
            return nil
        } catch {
            return "Expression invalide"
        }
    }

    private var sampleMatches: Bool {
        guard !sample.isEmpty, patternError == nil else { return false }
        let rule = DangerRule(name: name, pattern: pattern)
        return DangerGuard(rules: [rule]).evaluate(sample) != nil
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(existing == nil ? "Nouveau motif" : "Modifier le motif").font(.headline)

            TextField("Nom", text: $name, prompt: Text("Suppression récursive"))
            TextField("Expression régulière", text: $pattern, prompt: Text(#"\brm\s+-rf\b"#))
                .font(.system(.body, design: .monospaced))

            if let patternError {
                Label(patternError, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.red)
            }

            VStack(alignment: .leading, spacing: 4) {
                TextField("Essayer sur une commande", text: $sample, prompt: Text("rm -rf /var/log"))
                    .font(.system(.body, design: .monospaced))
                if !sample.isEmpty {
                    Label(
                        sampleMatches ? "Cette commande déclencherait la confirmation"
                                      : "Cette commande passerait sans confirmation",
                        systemImage: sampleMatches ? "checkmark.circle" : "circle"
                    )
                    .font(.caption)
                    .foregroundStyle(sampleMatches ? .orange : .secondary)
                }
            }

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button("Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(name.trimmed.isEmpty || pattern.isEmpty || patternError != nil)
            }
        }
        .padding(18)
        .frame(width: 440)
        .onAppear {
            name = existing?.name ?? ""
            pattern = existing?.pattern ?? ""
        }
    }

    private func submit() {
        var rule = existing ?? DangerRule(name: "", pattern: "")
        rule.name = name.trimmed
        rule.pattern = pattern
        Task { await preferences.save(rule) }
        dismiss()
    }
}
