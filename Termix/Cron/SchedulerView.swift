import SwiftUI

enum SchedulerWindow {
    static let identifier = "scheduler"
}

/// Les tâches planifiées d'un hôte : les branches à gauche, le contenu à droite.
struct SchedulerView: View {
    @State var model: SchedulerModel

    @State private var editing: EntryDraft?
    @State private var isShowingRawText = false
    @State private var rawText = ""
    @State private var isShowingHistory = false
    @State private var confirmation: PendingWrite?

    /// Une écriture en attente de confirmation sur un hôte de production.
    struct PendingWrite: Identifiable {
        let id = UUID()
        var summary: String
        var perform: () async -> Void
    }

    var body: some View {
        NavigationSplitView {
            branchList
                .navigationSplitViewColumnWidth(min: 220, ideal: 250, max: 320)
        } detail: {
            detail
        }
        .navigationTitle("Tâches planifiées — \(model.host.name)")
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Button {
                    Task { await model.load() }
                } label: {
                    Image(systemName: "arrow.clockwise")
                }
                .help("Relire la machine")
                .disabled(model.isLoading)
            }
        }
        .task { await model.load() }
        .sheet(item: $editing) { draft in
            EntryEditor(draft: draft, model: model) { line in
                submit(draft: draft, line: line)
            }
        }
        .sheet(isPresented: $isShowingHistory) {
            HistorySheet(model: model) { entry in
                isShowingHistory = false
                request(summary: "restaurer une version du \(model.formatted(entry.savedAt))") {
                    await model.restore(entry)
                }
            }
        }
        .sheet(item: $confirmation) { pending in
            ProductionWriteSheet(host: model.host, summary: pending.summary) {
                confirmation = nil
                Task { await pending.perform() }
            } cancel: {
                confirmation = nil
            }
        }
    }

    // MARK: - Branches

    private var branchList: some View {
        List(selection: Binding(
            get: { model.selection },
            set: { model.selection = $0 }
        )) {
            if !model.branches.isEmpty {
                Section("cron") {
                    ForEach(model.branches) { branch in
                        branchRow(branch)
                            .tag(SchedulerModel.Selection.branch(branch))
                    }
                }
            }
            if model.capabilities?.hasSystemd == true {
                Section("systemd") {
                    Label("Timers système", systemImage: "timer")
                        .tag(SchedulerModel.Selection.timers)
                }
            }
            Section {
                Label("Timers utilisateur non listés", systemImage: "info.circle")
                    .font(.caption2)
                    .foregroundStyle(.secondary)
                    .help(footnote)
            }
        }
        .listStyle(.sidebar)
    }

    private func branchRow(_ branch: CronBranch) -> some View {
        HStack(spacing: 6) {
            Image(systemName: branch.requiresRoot ? "lock.shield" : "person.crop.circle")
                .foregroundStyle(model.lockReason(for: branch) == nil ? Color.secondary : .orange)
            VStack(alignment: .leading, spacing: 1) {
                Text(branch.title)
                    .lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                if branch.isIgnoredByCron {
                    Text("ignoré par cron : le nom contient un caractère interdit")
                        .font(.caption2)
                        .foregroundStyle(.orange)
                        .lineLimit(nil)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
        }
        .help(model.lockReason(for: branch) ?? branch.id)
    }

    /// Dire ce qu'on ne montre pas vaut mieux qu'un « aucun timer » mensonger — mais une ligne
    /// suffit à l'écran, le détail va dans l'infobulle.
    private var footnote: String {
        """
        Les timers `systemctl --user` sont invisibles depuis une session non interactive : \
        Termix ne peut pas les lister, et afficher « aucun timer » serait faux. \
        Les dossiers /etc/cron.{hourly,daily,weekly,monthly} contiennent des scripts lancés par \
        run-parts, sans horaire à éditer.
        """
    }

    // MARK: - Détail

    @ViewBuilder
    private var detail: some View {
        VStack(spacing: 0) {
            banners
            switch model.selection {
            case let .branch(branch):
                crontab(branch)
            case .timers:
                timers
            case nil:
                ContentUnavailableView(
                    "Rien à afficher",
                    systemImage: "clock.badge.questionmark",
                    description: Text(model.capabilities?.hasCron == false
                                      ? "cron n'est pas installé sur cette machine."
                                      : "Sélectionnez une source à gauche.")
                )
            }
        }
    }

    @ViewBuilder
    private var banners: some View {
        if model.isOffline {
            banner(
                "Session fermée — données \(model.loadedAt.map { "du " + model.formatted($0) } ?? "non chargées"), lecture seule",
                systemImage: "wifi.slash",
                tint: .orange
            )
        }
        if let error = model.error {
            banner(error, systemImage: "exclamationmark.triangle.fill", tint: .red)
        }
        if let notice = model.notice {
            banner(notice, systemImage: "checkmark.circle.fill", tint: .green)
        }
    }

    private func banner(_ text: String, systemImage: String, tint: Color) -> some View {
        HStack(spacing: 8) {
            Image(systemName: systemImage)
            Text(text).font(.callout).textSelection(.enabled)
            Spacer(minLength: 0)
            Button {
                model.dismissNotice()
            } label: {
                Image(systemName: "xmark")
            }
            .buttonStyle(.plain)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 6)
        .foregroundStyle(tint)
        .background(tint.opacity(0.12))
    }

    @ViewBuilder
    private func crontab(_ branch: CronBranch) -> some View {
        if let document = model.document {
            VStack(alignment: .leading, spacing: 0) {
                header(branch)
                Divider()
                List {
                    ForEach(document.rows) { row in
                        rowView(row, in: document)
                    }
                }
                .listStyle(.inset)
            }
        } else {
            ProgressView().frame(maxWidth: .infinity, maxHeight: .infinity)
        }
    }

    private func header(_ branch: CronBranch) -> some View {
        HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 2) {
                Text(branch.title).font(.headline)
                Text("\(model.host.name) · fuseau \(model.timeZoneLabel)")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
            Spacer()
            if let reason = model.lockReason(for: branch) {
                Label(reason, systemImage: "lock.fill")
                    .font(.caption)
                    .foregroundStyle(.orange)
            }
            Button("Historique…") { isShowingHistory = true }
                .disabled(model.versions().isEmpty)
            Button("Nouvelle tâche…") {
                editing = EntryDraft(rowID: nil, branch: branch, schedule: "0 4 * * *",
                                     user: branch.dialect == .system ? "root" : nil, command: "")
            }
            .disabled(!model.isSelectionEditable)
        }
        .padding(12)
    }

    @ViewBuilder
    private func rowView(_ row: CrontabDocument.Row, in document: CrontabDocument) -> some View {
        switch row.kind {
        case let .entry(entry):
            entryRow(row, entry: entry)
        case let .environment(name, value):
            Label("\(name) = \(value)", systemImage: "equal.square")
                .font(.callout.monospaced())
                .foregroundStyle(.secondary)
        case .comment:
            Text(row.text)
                .font(.callout.monospaced())
                .foregroundStyle(.tertiary)
                .lineLimit(nil)
                .fixedSize(horizontal: false, vertical: true)
        case .blank:
            EmptyView()
        case let .unreadable(reason):
            // Jamais masquée ni réécrite : c'est le fichier de quelqu'un d'autre.
            VStack(alignment: .leading, spacing: 2) {
                Text(row.text).font(.callout.monospaced())
                Label("Ligne non comprise — \(reason). Conservée telle quelle.",
                      systemImage: "questionmark.circle")
                    .font(.caption2)
                    .foregroundStyle(.orange)
            }
        }
    }

    private func entryRow(_ row: CrontabDocument.Row, entry: CrontabDocument.Entry) -> some View {
        let occurrences = model.nextOccurrences(of: entry.schedule, count: 1)
        return HStack(alignment: .top, spacing: 10) {
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 6) {
                    Text(entry.schedule)
                        .font(.callout.monospaced().weight(.medium))
                    if let user = entry.user {
                        Text(user)
                            .font(.caption2)
                            .padding(.horizontal, 4)
                            .background(Color.secondary.opacity(0.15))
                            .clipShape(.rect(cornerRadius: 3))
                    }
                    if !CronExpression.isValid(entry.schedule) {
                        Label("horaire non analysable", systemImage: "exclamationmark.triangle")
                            .font(.caption2)
                            .foregroundStyle(.orange)
                    }
                }
                Text(entry.command)
                    .font(.callout.monospaced())
                    .foregroundStyle(.secondary)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
                    .textSelection(.enabled)
                if entry.hasUnescapedPercent {
                    Label("le « % » non échappé coupe la commande : la suite part sur son entrée standard",
                          systemImage: "text.insert")
                        .font(.caption2)
                        .foregroundStyle(.orange)
                }
                if let next = occurrences.first {
                    Text("prochaine : \(model.formatted(next))")
                        .font(.caption2)
                        .foregroundStyle(.tertiary)
                }
            }
            Spacer(minLength: 0)
            if model.isSelectionEditable, case let .branch(branch) = model.selection {
                Button("Modifier") {
                    editing = EntryDraft(
                        rowID: row.id, branch: branch, schedule: entry.schedule,
                        user: entry.user, command: entry.command
                    )
                }
                .controlSize(.small)
                Button("Supprimer", role: .destructive) {
                    request(summary: "supprimer « \(entry.command) »") {
                        await model.remove(rowID: row.id)
                    }
                }
                .controlSize(.small)
            }
        }
        .padding(.vertical, 2)
    }

    // MARK: - Timers

    private var timers: some View {
        List(model.timers) { timer in
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(timer.unit).font(.callout.weight(.medium))
                    Text(timer.activates.isEmpty ? "—" : timer.activates)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                    Text("prochaine : \(timer.next)")
                        .font(.caption2)
                        .foregroundStyle(.tertiary)
                }
                Spacer(minLength: 0)
                if let isEnabled = timer.isEnabled {
                    Text(isEnabled ? "activé" : "désactivé")
                        .font(.caption2)
                        .foregroundStyle(isEnabled ? .green : .secondary)
                }
                Menu("Actions") {
                    ForEach(CronService.TimerAction.allCases, id: \.self) { action in
                        Button(action.label) {
                            request(summary: "\(action.label.lowercased()) \(timer.unit)") {
                                await model.perform(action, on: timer.unit)
                            }
                        }
                    }
                }
                .fixedSize()
                .disabled(model.capabilities?.canSudo != true || model.isOffline)
            }
        }
        .overlay {
            if model.timers.isEmpty {
                ContentUnavailableView(
                    "Aucun timer système",
                    systemImage: "timer",
                    description: Text("Les timers utilisateur ne sont pas listés.")
                )
            }
        }
    }

    // MARK: - Écritures

    /// Sur un hôte de production, une confirmation unique nomme la machine et le fichier.
    private func request(summary: String, perform: @escaping () async -> Void) {
        guard model.host.isProduction else {
            Task { await perform() }
            return
        }
        confirmation = PendingWrite(summary: summary, perform: perform)
    }

    private func submit(draft: EntryDraft, line: String) {
        editing = nil
        let action = draft.rowID
        request(summary: action == nil ? "ajouter « \(line) »" : "remplacer par « \(line) »") {
            if let rowID = action {
                await model.patch(rowID: rowID, with: line)
            } else {
                await model.append(line)
            }
        }
    }
}

/// Ce que l'éditeur d'entrée manipule, avant de redevenir une ligne de texte.
struct EntryDraft: Identifiable {
    let id = UUID()
    /// `nil` pour une création.
    var rowID: Int?
    var branch: CronBranch
    var schedule: String
    var user: String?
    var command: String
}
