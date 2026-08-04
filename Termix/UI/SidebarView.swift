import SwiftUI

/// Barre latérale : pour l'instant les dispositions enregistrées ; les hôtes arrivent en J2.
struct SidebarView: View {
    let state: AppState
    let layouts: LayoutStore

    @State private var renaming: GridLayout?
    @State private var newName = ""

    var body: some View {
        List {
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
                                renaming = layout
                                newName = layout.name
                            }
                            Divider()
                            Button("Supprimer", role: .destructive) {
                                Task { await layouts.delete(layout.id) }
                            }
                        }
                }
            }

            if let error = layouts.lastError {
                Section {
                    Label(error, systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.orange)
                }
            }
        }
        .listStyle(.sidebar)
        .sheet(item: $renaming) { layout in
            NameSheet(title: "Renommer la disposition", name: $newName) { name in
                Task { await layouts.rename(layout.id, to: name) }
            }
        }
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
