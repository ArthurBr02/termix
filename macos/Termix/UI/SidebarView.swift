import SwiftUI

/// Barre latérale : les hôtes SSH et les dispositions enregistrées.
struct SidebarView: View {
    let state: AppState
    let layouts: LayoutStore
    let hosts: HostStore
    let workspaces: WorkspaceStore
    let snippets: SnippetStore
    let preferences: PreferencesStore
    /// Ouvre un workspace dans un nouvel onglet.
    let openInNewTab: (Workspace) -> Void

    /// Filtre commun à toutes les sections.
    @State private var query = ""
    /// Ligne sélectionnée, pour que la barre latérale dise ce qui est en cours.
    @State private var selection: SidebarItem?

    /// Ce qu'une ligne de la barre latérale désigne.
    enum SidebarItem: Hashable {
        case workspace(UUID)
        case host(UUID)
        case snippet(UUID)
        case layout(UUID)
    }

    /// Ouvre ce que désigne une ligne.
    ///
    /// Le simple clic ne fait que sélectionner : les lignes étaient des `Button`, qui dans une
    /// `List` mangent le premier clic et brouillent le clic droit — d'où les clics répétés. Le
    /// contenu est désormais nu, la `List` gère surbrillance, clic droit et clavier, et
    /// l'ouverture se fait au double-clic ou sur Entrée, comme partout ailleurs sur macOS.
    private func perform(_ item: SidebarItem) {
        switch item {
        case let .workspace(id):
            if let workspace = workspaces[id] { state.open(workspace) }
        case let .host(id):
            state.openHost(id)
        case let .snippet(id):
            if let snippet = snippets[id] { state.requestSnippet(snippet) }
        case let .layout(id):
            if let layout = layouts.layouts.first(where: { $0.id == id }) { state.apply(layout) }
        }
    }

    @State private var renamingLayout: GridLayout?
    @State private var layoutName = ""
    @State private var renamingWorkspace: Workspace?
    @State private var workspaceName = ""
    @State private var editingHost: HostEditorTarget?
    @State private var deletionCandidate: TermixHost?
    @State private var channelReport: ChannelReport?
    @State private var editingSnippet: SnippetEditorTarget?
    @State private var renamingCategory: CategoryTarget?
    @State private var dissolvingCategory: String?
    @State private var categorizingHost: TermixHost?
    @State private var categoryName = ""
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        List(selection: $selection) {
            workspacesSection
            hostsSection
            snippetsSection
            layoutsSection
            problemsSection
            if isSearching, !hasAnyResult {
                Text("Rien ne correspond à « \(query) »")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .listStyle(.sidebar)
        .searchable(text: $query, placement: .sidebar, prompt: "Filtrer")
        .onKeyPress(.return) {
            guard let selection else { return .ignored }
            perform(selection)
            return .handled
        }
        .sheet(item: $editingSnippet) { target in
            SnippetEditor(existing: target.snippet, snippets: snippets)
        }
        .sheet(item: $renamingLayout) { layout in
            NameSheet(title: "Renommer la disposition", name: $layoutName) { name in
                Task { await layouts.rename(layout.id, to: name) }
            }
        }
        .sheet(item: $renamingWorkspace) { workspace in
            NameSheet(title: "Renommer le workspace", name: $workspaceName) { name in
                Task { await workspaces.rename(workspace.id, to: name) }
            }
        }
        .sheet(item: $editingHost) { target in
            HostEditor(existing: target.host, hosts: hosts)
        }
        .sheet(item: $renamingCategory) { target in
            NameSheet(title: "Renommer la catégorie", name: $categoryName) { name in
                Task { await hosts.rename(category: target.name, to: name) }
            }
        }
        .sheet(item: $categorizingHost) { host in
            NameSheet(title: "Ranger « \(host.name) » dans…", name: $categoryName) { name in
                Task { await hosts.setCategory(name, for: host.id) }
            }
        }
        .confirmationDialog(
            "Dissoudre « \(dissolvingCategory ?? "") » ?",
            isPresented: .init(
                get: { dissolvingCategory != nil },
                set: { if !$0 { dissolvingCategory = nil } }
            ),
            presenting: dissolvingCategory
        ) { category in
            Button("Dissoudre", role: .destructive) {
                Task { await hosts.clearCategory(category) }
            }
        } message: { category in
            Text("Les \(hosts.hosts(in: category).count) hôte(s) du groupe passent dans "
                 + "« Sans catégorie ». Aucune fiche n'est supprimée.")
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
        .alert(
            channelReport?.title ?? "",
            isPresented: .init(get: { channelReport != nil }, set: { if !$0 { channelReport = nil } }),
            presenting: channelReport
        ) { _ in
            Button("OK", role: .cancel) {}
        } message: { report in
            Text(report.message)
        }
    }

    // MARK: - Canal de contrôle

    /// Sans ce point d'entrée, le canal serait invisible : la commande passe par la connexion déjà
    /// ouverte, sans rien écrire dans le pane.
    private func testControlChannel(_ host: TermixHost) {
        guard let channel = hosts.controlChannel(for: host.id) else {
            channelReport = ChannelReport(
                host: host.name,
                message: hosts.multiplexingError ?? "Fiche inutilisable pour un canal de contrôle."
            )
            return
        }
        Task {
            do {
                let output = try await channel.run("uname -sr; uptime")
                let text = output.text.trimmingCharacters(in: .whitespacesAndNewlines)
                channelReport = ChannelReport(host: host.name, message: text)
            } catch {
                channelReport = ChannelReport(host: host.name, message: String(describing: error))
            }
        }
    }

    // MARK: - Filtre et repli

    private var isSearching: Bool { !query.trimmed.isEmpty }

    /// Vrai si l'un des champs correspond à la saisie. Le même classement approximatif que la
    /// palette : on cherche « px1 » sans se demander si on tape un nom ou une adresse.
    private func matches(_ fields: String?...) -> Bool {
        guard isSearching else { return true }
        return fields.contains { field in
            guard let field else { return false }
            return FuzzyMatch.score(query.trimmed, in: field) != nil
        }
    }

    private var filteredWorkspaces: [Workspace] {
        workspaces.workspaces.filter { matches($0.name) }
    }

    private var filteredHosts: [TermixHost] {
        hosts.hosts.filter { matches($0.name, $0.subtitle, $0.note, $0.category) }
    }

    private var filteredSnippets: [Snippet] {
        snippets.snippets.filter { matches($0.name, $0.body, $0.note) }
    }

    private var filteredLayouts: [GridLayout] {
        layouts.layouts.filter { matches($0.name) }
    }

    private var hasAnyResult: Bool {
        !filteredWorkspaces.isEmpty || !filteredHosts.isEmpty
            || !filteredSnippets.isEmpty || !filteredLayouts.isEmpty
    }

    /// Une section repliée le reste d'un lancement à l'autre — mais une recherche déplie tout :
    /// masquer un résultat derrière un triangle fermé donnerait « rien ne correspond » à tort.
    private func isExpanded(_ identifier: String) -> Bool {
        isSearching || !preferences.collapsedSidebarSections.contains(identifier)
    }

    private func toggle(_ identifier: String) {
        guard !isSearching else { return }
        let collapsed = preferences.collapsedSidebarSections.contains(identifier)
        Task { await preferences.setSidebarSection(identifier, collapsed: !collapsed) }
    }

    /// En-tête de section : chevron **toujours affiché**, pas seulement au survol comme le fait le
    /// repli natif de `Section(isExpanded:)` — un bouton qu'on ne voit pas n'existe pas.
    private func sectionHeader(
        _ title: String, identifier: String, @ViewBuilder trailing: () -> some View = { EmptyView() }
    ) -> some View {
        HStack(spacing: 4) {
            Image(systemName: isExpanded(identifier) ? "chevron.down" : "chevron.forward")
                .font(.system(size: 9, weight: .bold))
                .foregroundStyle(.secondary)
                .frame(width: 10)
            Text(title)
            Spacer(minLength: 4)
            trailing()
        }
        .contentShape(.rect)
        .onTapGesture { toggle(identifier) }
        .help(isSearching
              ? "Une recherche est en cours : toutes les sections sont dépliées"
              : (isExpanded(identifier) ? "Replier la section" : "Déplier la section"))
    }

    // MARK: - Workspaces

    private var workspacesSection: some View {
        Section {
            if isExpanded("workspaces") {
            if workspaces.workspaces.isEmpty {
                Text("Aucun workspace. Cmd+Maj+S pour enregistrer celui-ci.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
            }
            ForEach(filteredWorkspaces) { workspace in
                WorkspaceRow(
                    workspace: workspace,
                    isCurrent: state.workspace?.id == workspace.id,
                    missingHosts: workspace.referencedHostIDs.filter { hosts[$0] == nil }.count
                )
                .tag(SidebarItem.workspace(workspace.id))
                // `simultaneousGesture` et non `onTapGesture` : ce dernier consomme le clic, et
                // la `List` ne verrait plus passer la sélection. Là, les deux ont lieu.
                .simultaneousGesture(TapGesture(count: 2).onEnded {
                    perform(.workspace(workspace.id))
                })
                .contextMenu {
                    Button("Ouvrir ici") { state.open(workspace) }
                    Button("Ouvrir dans un onglet") { openInNewTab(workspace) }
                    Divider()
                    Button("Remplacer par la fenêtre actuelle") {
                        Task {
                            await workspaces.save(
                                state.captureWorkspace(named: workspace.name, reusing: workspace)
                            )
                        }
                    }
                    Button("Renommer…") {
                        renamingWorkspace = workspace
                        workspaceName = workspace.name
                    }
                    Divider()
                    Button("Supprimer", role: .destructive) {
                        Task { await workspaces.delete(workspace.id) }
                    }
                }
            }
            }
        } header: {
            sectionHeader("Workspaces", identifier: "workspaces")
        }
    }

    // MARK: - Hôtes

    /// Les hôtes filtrés, groupés. `nil` est le groupe des sans-catégorie, toujours en dernier.
    private var hostGroups: [(category: String?, hosts: [TermixHost])] {
        let visible = filteredHosts
        var groups = Dictionary(grouping: visible) { $0.category }
            .filter { $0.key != nil }
            .map { (category: $0.key, hosts: $0.value) }
            .sorted { ($0.category ?? "").localizedStandardCompare($1.category ?? "") == .orderedAscending }
        let loose = visible.filter { $0.category == nil }
        if !loose.isEmpty { groups.append((category: nil, hosts: loose)) }
        return groups
    }

    private func categoryIdentifier(_ category: String?) -> String {
        "hosts:\(category ?? "#sans")"
    }

    private var hostsSection: some View {
        Section {
            if isExpanded("hosts") {
                if hosts.hosts.isEmpty {
                    Text("Aucun hôte. Utilisez « + » pour en créer un.")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                        .lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                }
                // Tant que personne ne range ses hôtes, la section reste exactement ce qu'elle
                // était : pas de sous-en-tête, pas d'indentation.
                if hosts.categories.isEmpty {
                    ForEach(filteredHosts) { host in hostRow(host) }
                } else {
                    ForEach(hostGroups, id: \.category) { group in
                        categoryHeader(group.category, count: group.hosts.count)
                        if isExpanded(categoryIdentifier(group.category)) {
                            ForEach(group.hosts) { host in
                                hostRow(host).padding(.leading, 12)
                            }
                        }
                    }
                }
            }
        } header: {
            sectionHeader("Hôtes", identifier: "hosts") {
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

    private func categoryHeader(_ category: String?, count: Int) -> some View {
        let identifier = categoryIdentifier(category)
        return HStack(spacing: 4) {
            Image(systemName: isExpanded(identifier) ? "chevron.down" : "chevron.forward")
                .font(.system(size: 8, weight: .bold))
                .foregroundStyle(.tertiary)
                .frame(width: 10)
            Text(category ?? "Sans catégorie")
                .font(.caption.weight(.medium))
                .foregroundStyle(category == nil ? AnyShapeStyle(.tertiary) : AnyShapeStyle(.secondary))
            Text("\(count)")
                .font(.caption2)
                .foregroundStyle(.tertiary)
            Spacer(minLength: 0)
        }
        .contentShape(.rect)
        .onTapGesture { toggle(identifier) }
        .selectionDisabled()
        .contextMenu {
            if let category {
                Button("Renommer…") {
                    categoryName = category
                    renamingCategory = CategoryTarget(name: category)
                }
                Button("Dissoudre le groupe") { dissolvingCategory = category }
            }
        }
    }

    private func hostRow(_ host: TermixHost) -> some View {
        HostRow(host: host)
            .tag(SidebarItem.host(host.id))
            .simultaneousGesture(TapGesture(count: 2).onEnded {
                perform(.host(host.id))
            })
            .contextMenu {
                Button("Ouvrir dans ce pane") { state.openHost(host.id) }
                Button("Ouvrir dans un nouveau pane") { state.openHostInNewPane(host.id) }
                Divider()
                Button("Explorer les fichiers…") { openWindow(id: FileBrowserWindow.identifier, value: host.id) }
                Button("Tâches planifiées…") { openWindow(id: SchedulerWindow.identifier, value: host.id) }
                Divider()
                Button("Tester le canal de contrôle") { testControlChannel(host) }
                Divider()
                Menu("Catégorie") {
                    ForEach(hosts.categories, id: \.self) { category in
                        Toggle(category, isOn: .init(
                            get: { host.category == category },
                            set: { _ in
                                Task { await hosts.setCategory(category, for: host.id) }
                            }
                        ))
                    }
                    if !hosts.categories.isEmpty { Divider() }
                    Button("Aucune") { Task { await hosts.setCategory(nil, for: host.id) } }
                    Button("Nouvelle…") {
                        categorizingHost = host
                        categoryName = ""
                    }
                }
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

    // MARK: - Snippets

    private var snippetsSection: some View {
        Section {
            if isExpanded("snippets") {
            if snippets.snippets.isEmpty {
                Text("Aucun snippet. Utilisez « + » pour en créer un.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
            }
            ForEach(filteredSnippets) { snippet in
                SnippetRow(snippet: snippet)
                    .tag(SidebarItem.snippet(snippet.id))
                    .simultaneousGesture(TapGesture(count: 2).onEnded {
                        perform(.snippet(snippet.id))
                    })
                    .contextMenu {
                        Button("Envoyer…") { state.requestSnippet(snippet) }
                        Divider()
                        Button("Modifier…") { editingSnippet = SnippetEditorTarget(snippet: snippet) }
                        Button("Dupliquer") {
                            var copy = snippet
                            copy.id = UUID()
                            copy.name = "\(snippet.name) (copie)"
                            Task { await snippets.save(copy) }
                        }
                        Button("Supprimer", role: .destructive) {
                            Task { await snippets.delete(snippet.id) }
                        }
                    }
            }
            }
        } header: {
            sectionHeader("Snippets", identifier: "snippets") {
                Button {
                    editingSnippet = SnippetEditorTarget(snippet: nil)
                } label: {
                    Image(systemName: "plus")
                }
                .buttonStyle(.plain)
                .help("Nouveau snippet")
            }
        }
    }

    // MARK: - Dispositions

    private var layoutsSection: some View {
        Section {
            if isExpanded("layouts") {
            if layouts.layouts.isEmpty {
                Text("Aucune disposition enregistrée")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
            }
            ForEach(filteredLayouts) { layout in
                LayoutRow(layout: layout)
                    .tag(SidebarItem.layout(layout.id))
                    .simultaneousGesture(TapGesture(count: 2).onEnded {
                        perform(.layout(layout.id))
                    })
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
        } header: {
            sectionHeader("Dispositions", identifier: "layouts")
        }
    }

    @ViewBuilder
    private var problemsSection: some View {
        let messages = [
            layouts.lastError, hosts.lastError, hosts.multiplexingError,
            workspaces.lastError, snippets.lastError, state.lastConnectionError,
        ].compactMap(\.self)
        if !messages.isEmpty {
            Section("Problèmes") {
                ForEach(messages, id: \.self) { message in
                    // Un message d'erreur tronqué ne sert à rien : c'est justement le texte qu'il
                    // faut pouvoir lire en entier.
                    Label(message, systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.orange)
                        .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
                        .textSelection(.enabled)
                }
            }
        }
    }
}

/// Sortie brute de l'hôte ou message d'erreur, sans reformulation.
struct ChannelReport: Identifiable {
    let id = UUID()
    let host: String
    let message: String

    var title: String { "Canal de contrôle — \(host)" }
}

/// Cible de la feuille d'édition. Un `Optional<TermixHost>` ne suffit pas : `nil` veut dire
/// « création », pas « feuille fermée ».
struct HostEditorTarget: Identifiable {
    let host: TermixHost?
    var id: String { host?.id.uuidString ?? "#nouveau" }
}

struct CategoryTarget: Identifiable {
    let name: String
    var id: String { name }
}

private struct WorkspaceRow: View {
    let workspace: Workspace
    let isCurrent: Bool
    /// Hôtes référencés qui n'existent plus : les panes concernés s'ouvriront orphelins.
    let missingHosts: Int

    @State private var isPreviewing = false

    var body: some View {
            HStack(spacing: 8) {
                LayoutThumbnail(layout: workspace.layout)
                    .frame(width: 34, height: 24)
                VStack(alignment: .leading, spacing: 1) {
                    HStack(spacing: 4) {
                        Text(workspace.name).lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                        if isCurrent {
                            Image(systemName: "circle.fill")
                                .font(.system(size: 5))
                                .foregroundStyle(.tint)
                                .help("Workspace ouvert dans cette fenêtre")
                        }
                    }
                    HStack(spacing: 4) {
                        Text("\(workspace.paneCount) panes")
                        if missingHosts > 0 {
                            Text("· \(missingHosts) hôte(s) manquant(s)")
                                .foregroundStyle(Color.orange)
                        }
                    }
                    .font(.caption2)
                    .foregroundStyle(Color.secondary)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
            // Un survol bouton enfoncé est un glisser, pas un survol. Présenter un popover à ce
            // moment-là le fait ordonner comme fenêtre enfant pendant qu'AppKit démonte la session
            // de glisser — et si un dépôt vient d'ouvrir une feuille, l'app meurt sur une exception.
            .onHover { isPreviewing = $0 && NSEvent.pressedMouseButtons == 0 }
            .popover(isPresented: $isPreviewing, arrowEdge: .trailing) {
                VStack(spacing: 6) {
                    LayoutThumbnail(layout: workspace.layout, lineWidth: 1.5, cornerRadius: 4)
                        .frame(width: 180, height: 120)
                    Text(workspace.name).font(.caption)
                }
                .padding(10)
            }
    }
}

private struct HostRow: View {
    let host: TermixHost

    var body: some View {
            HStack(spacing: 8) {
                Image(systemName: host.symbolName ?? "server.rack")
                    .foregroundStyle(host.isProduction ? Color.red : Color.secondary)
                    .frame(width: 16)
                VStack(alignment: .leading, spacing: 1) {
                    HStack(spacing: 4) {
                        Text(host.name).lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                        if host.isProduction {
                            Text("PROD")
                                .font(.system(size: 8, weight: .bold))
                                .foregroundStyle(.red)
                        }
                    }
                    Text(host.subtitle)
                        .font(.caption2)
                        .foregroundStyle(Color.secondary)
                        .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
            .help(host.note ?? host.subtitle)
    }
}

private struct SnippetRow: View {
    let snippet: Snippet

    var body: some View {
            HStack(spacing: 8) {
                Image(systemName: "text.append")
                    .foregroundStyle(Color.secondary)
                    .frame(width: 16)
                VStack(alignment: .leading, spacing: 1) {
                    HStack(spacing: 4) {
                        Text(snippet.name).lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                        if !snippet.variables.isEmpty {
                            Image(systemName: "curlybraces")
                                .font(.system(size: 8))
                                .foregroundStyle(.tint)
                                .help("\(snippet.variables.count) variable(s) à remplir")
                        }
                    }
                    Text(snippet.body)
                        .font(.caption2.monospaced())
                        .foregroundStyle(Color.secondary)
                        .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
            .help(snippet.note ?? snippet.body)
    }
}

/// Une ligne de disposition : vignette compacte, et aperçu agrandi au survol.
private struct LayoutRow: View {
    let layout: GridLayout

    @State private var isPreviewing = false

    var body: some View {
            HStack(spacing: 8) {
                LayoutThumbnail(layout: layout)
                    .frame(width: 34, height: 24)
                VStack(alignment: .leading, spacing: 1) {
                    Text(layout.name).lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                    Text("\(layout.cells.count) panes")
                        .font(.caption2)
                        .foregroundStyle(Color.secondary)
                }
                Spacer(minLength: 0)
            }
            .contentShape(.rect)
            // Un survol bouton enfoncé est un glisser, pas un survol. Présenter un popover à ce
            // moment-là le fait ordonner comme fenêtre enfant pendant qu'AppKit démonte la session
            // de glisser — et si un dépôt vient d'ouvrir une feuille, l'app meurt sur une exception.
            .onHover { isPreviewing = $0 && NSEvent.pressedMouseButtons == 0 }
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
