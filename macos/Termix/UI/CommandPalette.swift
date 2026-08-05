import SwiftUI

/// Recherche unifiée sur les hôtes, workspaces, dispositions et snippets.
///
/// Une seule liste et un seul champ : l'utilisateur cherche « px1 » sans avoir à décider d'abord
/// s'il cherche un hôte ou un workspace.
struct CommandPalette: View {
    let hosts: HostStore
    let workspaces: WorkspaceStore
    let layouts: LayoutStore
    let snippets: SnippetStore
    let perform: (Entry) -> Void

    @Environment(\.dismiss) private var dismiss
    @State private var query = ""
    @State private var selection = 0
    @FocusState private var isFieldFocused: Bool

    struct Entry: Identifiable, Equatable {
        enum Kind: Equatable {
            case host(UUID)
            case workspace(UUID)
            case layout(UUID)
            case snippet(UUID)
        }

        let id: UUID
        var kind: Kind
        var title: String
        var subtitle: String
        var symbol: String
        /// Rang d'origine, pour départager deux scores égaux sans réordonner à chaque frappe.
        var order: Int
        var isProduction = false
    }

    private var results: [Entry] {
        let scored = entries.compactMap { entry -> (Entry, Int)? in
            // Le sous-titre compte, mais moins : « root@192.168.1.32 » doit pouvoir se chercher
            // sans que l'adresse prenne le pas sur le nom de la fiche.
            guard let title = FuzzyMatch.score(query, in: entry.title) else {
                guard let subtitle = FuzzyMatch.score(query, in: entry.subtitle) else { return nil }
                return (entry, subtitle / 2)
            }
            return (entry, title)
        }
        return scored
            .sorted { ($0.1, $1.0.order) > ($1.1, $0.0.order) }
            .map(\.0)
    }

    private var entries: [Entry] {
        var order = 0
        var all: [Entry] = []

        for host in hosts.hosts {
            let subtitle = host.category.map { "\($0) · \(host.subtitle)" } ?? host.subtitle
            all.append(Entry(
                id: host.id, kind: .host(host.id), title: host.name, subtitle: subtitle,
                symbol: host.symbolName ?? "server.rack", order: order, isProduction: host.isProduction
            ))
            order += 1
        }
        for workspace in workspaces.workspaces {
            all.append(Entry(
                id: workspace.id, kind: .workspace(workspace.id), title: workspace.name,
                subtitle: "Workspace · \(workspace.paneCount) panes",
                symbol: "square.grid.2x2", order: order
            ))
            order += 1
        }
        for layout in layouts.layouts {
            all.append(Entry(
                id: layout.id, kind: .layout(layout.id), title: layout.name,
                subtitle: "Disposition · \(layout.cells.count) panes",
                symbol: "rectangle.split.2x2", order: order
            ))
            order += 1
        }
        for snippet in snippets.snippets {
            all.append(Entry(
                id: snippet.id, kind: .snippet(snippet.id), title: snippet.name,
                subtitle: snippet.note ?? snippet.body, symbol: "text.append", order: order
            ))
            order += 1
        }
        return all
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                TextField("Hôte, workspace, disposition, snippet…", text: $query)
                    .textFieldStyle(.plain)
                    .font(.title3)
                    .focused($isFieldFocused)
                    .onSubmit(activateSelection)
            }
            .padding(14)

            Divider()

            if results.isEmpty {
                Text("Rien ne correspond")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity, minHeight: 120)
            } else {
                list
            }
        }
        .frame(width: 560, height: 380)
        .onAppear { isFieldFocused = true }
        .onChange(of: query) { selection = 0 }
        .onKeyPress(.downArrow) { move(1) }
        .onKeyPress(.upArrow) { move(-1) }
        .onKeyPress(.escape) {
            dismiss()
            return .handled
        }
    }

    private var list: some View {
        ScrollViewReader { proxy in
            ScrollView {
                LazyVStack(spacing: 0) {
                    ForEach(Array(results.enumerated()), id: \.element.id) { index, entry in
                        row(entry, isSelected: index == selection)
                            .id(entry.id)
                            .contentShape(.rect)
                            .onTapGesture { perform(entry) }
                    }
                }
            }
            .onChange(of: selection) {
                guard results.indices.contains(selection) else { return }
                proxy.scrollTo(results[selection].id)
            }
        }
    }

    private func row(_ entry: Entry, isSelected: Bool) -> some View {
        HStack(spacing: 10) {
            Image(systemName: entry.symbol)
                .frame(width: 18)
                .foregroundStyle(entry.isProduction ? .red : .secondary)
            VStack(alignment: .leading, spacing: 1) {
                HStack(spacing: 4) {
                    Text(entry.title)
                    if entry.isProduction {
                        Text("PROD").font(.system(size: 8, weight: .bold)).foregroundStyle(.red)
                    }
                }
                Text(entry.subtitle)
                    .font(.caption2)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 6)
        .background(isSelected ? Color.accentColor.opacity(0.25) : .clear)
    }

    private func move(_ delta: Int) -> KeyPress.Result {
        guard !results.isEmpty else { return .handled }
        selection = (selection + delta + results.count) % results.count
        return .handled
    }

    private func activateSelection() {
        guard results.indices.contains(selection) else { return }
        perform(results[selection])
    }
}
