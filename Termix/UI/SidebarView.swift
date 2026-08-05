import SwiftUI

/// Barre latérale : les hôtes SSH et les dispositions enregistrées.
struct SidebarView: View {
    let state: AppState
    let layouts: LayoutStore
    let hosts: HostStore

    @State private var renamingLayout: GridLayout?
    @State private var layoutName = ""
    @State private var editingHost: HostEditorTarget?
    @State private var deletionCandidate: TermixHost?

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
            "Supprimer « \(deletionCandidate?.name ?? "") » ?",
            isPresented: .init(get: { deletionCandidate != nil }, set: { if !$0 { deletionCandidate = nil } }),
            presenting: deletionCandidate
        ) { host in
            Button("Supprimer", role: .destructive) {
                Task { await hosts.delete(host.id) }
            }
        } message: { _ in
            Text("La fiche est retirée de hosts.json. Les hôtes qui l'utilisaient comme rebond "
                 + "perdent ce rebond.")
        }
    }

    // MARK: - Hôtes

    private var hostsSection: some View {
        Section {
            if hosts.hosts.isEmpty {
                Text("Aucun hôte. Utilisez « + » pour en créer un.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
            ForEach(hosts.hosts) { host in
                HostRow(host: host) { state.openHost(host.id) }
                    .contextMenu {
                        Button("Ouvrir dans ce pane") { state.openHost(host.id) }
                        Button("Ouvrir dans un nouveau pane") { state.openHostInNewPane(host.id) }
                        Divider()
                        Button("Modifier…") { editingHost = HostEditorTarget(host: host) }
                        Button("Dupliquer") {
                            var copy = host
                            copy.id = UUID()
                            copy.name = "\(host.name) (copie)"
                            copy.lastConnected = nil
                            Task { await hosts.save(copy) }
                        }
                        Button("Supprimer", role: .destructive) { deletionCandidate = host }
                        Divider()
                        Toggle("Hôte de production", isOn: .init(
                            get: { host.isProduction },
                            set: { value in
                                Task { await hosts.setProduction(value, for: host.id) }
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
        let messages = [layouts.lastError, hosts.lastError, state.lastConnectionError]
            .compactMap(\.self)
        if !messages.isEmpty {
            Section("Problèmes") {
                ForEach(messages, id: \.self) { message in
                    Label(message, systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.orange)
                }
            }
        }
    }
}

/// Cible de la feuille d'édition. Un `Optional<TermixHost>` ne suffit pas : `nil` veut dire
/// « création », pas « feuille fermée ».
struct HostEditorTarget: Identifiable {
    let host: TermixHost?
    var id: String { host?.id.uuidString ?? "#nouveau" }
}

private struct HostRow: View {
    let host: TermixHost
    let open: () -> Void

    var body: some View {
        Button(action: open) {
            HStack(spacing: 8) {
                Image(systemName: host.symbolName ?? "server.rack")
                    .foregroundStyle(host.isProduction ? .red : .secondary)
                    .frame(width: 16)
                VStack(alignment: .leading, spacing: 1) {
                    HStack(spacing: 4) {
                        Text(host.name).lineLimit(1)
                        if host.isProduction {
                            Text("PROD")
                                .font(.system(size: 8, weight: .bold))
                                .foregroundStyle(.red)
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
        .help(host.note ?? host.subtitle)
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
