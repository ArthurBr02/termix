import SwiftUI

/// Barre latérale : les hôtes SSH et les dispositions enregistrées.
struct SidebarView: View {
    let state: AppState
    let layouts: LayoutStore
    let hosts: HostStore

    @State private var renamingLayout: GridLayout?
    @State private var layoutName = ""
    @State private var editingHost: HostEditorTarget?
    @State private var deletionCandidate: SSHHost?

    var body: some View {
        List {
            hostsSection
            layoutsSection
            problemsSection
        }
        .listStyle(.sidebar)
        .sheet(item: $renamingLayout) { layout in
            NameSheet(title: "Renommer la disposition", name: $layoutName) { name in
                Task { await layouts.rename(layout.id, to: name) }
            }
        }
        .sheet(item: $editingHost) { target in
            HostEditor(existing: target.host, hosts: hosts)
        }
        .confirmationDialog(
            "Supprimer « \(deletionCandidate?.alias ?? "") » ?",
            isPresented: .init(get: { deletionCandidate != nil }, set: { if !$0 { deletionCandidate = nil } }),
            presenting: deletionCandidate
        ) { host in
            Button("Supprimer", role: .destructive) {
                Task { await hosts.delete(alias: host.alias) }
            }
        } message: { _ in
            Text("L'hôte est retiré de ~/.ssh/config.d/termix.conf. Votre ~/.ssh/config n'est pas touché.")
        }
    }

    // MARK: - Hôtes

    private var hostsSection: some View {
        Section {
            if hosts.hosts.isEmpty {
                Text("Aucun hôte dans votre ssh_config")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            ForEach(hosts.hosts) { host in
                HostRow(host: host) { state.openHost(host.alias) }
                    .contextMenu {
                        Button("Ouvrir dans ce pane") { state.openHost(host.alias) }
                        Button("Ouvrir dans un nouveau pane") { state.openHostInNewPane(host.alias) }
                        Divider()
                        if host.isManaged {
                            Button("Modifier…") {
                                Task {
                                    guard let editable = await hosts.editableHost(alias: host.alias)
                                    else { return }
                                    editingHost = HostEditorTarget(host: editable)
                                }
                            }
                            Button("Supprimer", role: .destructive) { deletionCandidate = host }
                        } else {
                            // Termix n'édite que ce qu'il a écrit. Pour le reste, il dit où
                            // regarder plutôt que de toucher au fichier de l'utilisateur.
                            Text("Déclaré dans \(host.origin.description)")
                        }
                        Divider()
                        Toggle("Hôte de production", isOn: .init(
                            get: { host.metadata.isProduction },
                            set: { value in
                                Task { await hosts.update({ $0.isProduction = value }, for: host.alias) }
                            }
                        ))
                    }
            }
        } header: {
            HStack {
                Text("Hôtes")
                Spacer()
                Button {
                    editingHost = HostEditorTarget(host: nil)
                } label: {
                    Image(systemName: "plus")
                }
                .buttonStyle(.plain)
                .help("Nouvel hôte")
            }
        }
    }

    // MARK: - Dispositions

    private var layoutsSection: some View {
        Section("Dispositions") {
            if layouts.layouts.isEmpty {
                Text("Aucune disposition enregistrée")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            ForEach(layouts.layouts) { layout in
                LayoutRow(layout: layout) { state.apply(layout) }
                    .contextMenu {
                        Button("Appliquer") { state.apply(layout) }
                        Button("Renommer…") {
                            renamingLayout = layout
                            layoutName = layout.name
                        }
                        Divider()
                        Button("Supprimer", role: .destructive) {
                            Task { await layouts.delete(layout.id) }
                        }
                    }
            }
        }
    }

    @ViewBuilder
    private var problemsSection: some View {
        let messages = [layouts.lastError, hosts.lastError].compactMap(\.self)
        if !messages.isEmpty || !hosts.diagnostics.isEmpty {
            Section("Problèmes") {
                ForEach(messages, id: \.self) { message in
                    Label(message, systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.orange)
                }
                // Les diagnostics du ssh_config ne sont pas des erreurs de Termix : ce sont des
                // lignes qu'il n'a pas comprises, et l'utilisateur a le droit de savoir lesquelles.
                ForEach(hosts.diagnostics, id: \.description) { diagnostic in
                    Text(diagnostic.description)
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                }
            }
        }
    }
}

/// Cible de la feuille d'édition. Un `Optional<ManagedHost>` ne suffit pas : `nil` veut dire
/// « création », pas « feuille fermée ».
struct HostEditorTarget: Identifiable {
    let host: ManagedHost?
    var id: String { host?.alias ?? "#nouveau" }
}

private struct HostRow: View {
    let host: SSHHost
    let open: () -> Void

    var body: some View {
        Button(action: open) {
            HStack(spacing: 8) {
                Image(systemName: host.metadata.symbolName ?? "server.rack")
                    .foregroundStyle(host.metadata.isProduction ? .red : .secondary)
                    .frame(width: 16)
                VStack(alignment: .leading, spacing: 1) {
                    HStack(spacing: 4) {
                        Text(host.alias).lineLimit(1)
                        if !host.isManaged {
                            Image(systemName: "lock")
                                .font(.system(size: 8))
                                .foregroundStyle(.tertiary)
                                .help("Déclaré hors de Termix : lecture seule")
                        }
                    }
                    Text(host.subtitle)
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
        }
        .buttonStyle(.plain)
        .help(host.resolved.isComplete
              ? host.origin.description
              : "\(host.origin.description) — résolution partielle : "
                + "\(host.resolved.skippedMatchBlocks.count) bloc(s) Match non évaluables")
    }
}

/// Une ligne de disposition : vignette compacte, et aperçu agrandi au survol.
private struct LayoutRow: View {
    let layout: GridLayout
    let apply: () -> Void

    @State private var isPreviewing = false

    var body: some View {
        Button(action: apply) {
            HStack(spacing: 8) {
                LayoutThumbnail(layout: layout)
                    .frame(width: 34, height: 24)
                VStack(alignment: .leading, spacing: 1) {
                    Text(layout.name).lineLimit(1)
                    Text("\(layout.cells.count) panes")
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
        }
        .buttonStyle(.plain)
        .onHover { isPreviewing = $0 }
        .popover(isPresented: $isPreviewing, arrowEdge: .trailing) {
            VStack(spacing: 6) {
                LayoutThumbnail(layout: layout, lineWidth: 1.5, cornerRadius: 4)
                    .frame(width: 180, height: 120)
                Text(layout.name).font(.caption)
            }
            .padding(10)
        }
    }
}

/// Petite feuille de saisie d'un nom, réutilisée par l'enregistrement et le renommage.
struct NameSheet: View {
    let title: String
    @Binding var name: String
    let confirm: (String) -> Void

    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(title).font(.headline)
            TextField("Nom", text: $name)
                .textFieldStyle(.roundedBorder)
                .frame(width: 260)
                .onSubmit(submit)
            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                Button("Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(18)
    }

    private func submit() {
        confirm(name)
        dismiss()
    }
}
