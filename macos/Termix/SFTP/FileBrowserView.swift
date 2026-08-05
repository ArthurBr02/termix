import SwiftUI
import UniformTypeIdentifiers

enum FileBrowserWindow {
    static let identifier = "file-browser"
}

/// Navigateur de fichiers : le Mac à gauche, l'hôte à droite, les transferts en bas.
struct FileBrowserView: View {
    @State private var model: FileBrowserModel
    @State private var newDirectoryName = ""
    @State private var isCreatingDirectory = false
    @State private var renaming: SFTPService.Entry?
    @State private var newName = ""
    @State private var deletionCandidate: SFTPService.Entry?

    init(host: TermixHost, service: SFTPService) {
        _model = State(initialValue: FileBrowserModel(host: host, service: service))
    }

    var body: some View {
        VStack(spacing: 0) {
            HSplitView {
                localPane
                remotePane
            }
            if let details = inspected {
                Divider()
                FileInspector(details: details)
            }
            if !model.editSessions.isEmpty {
                Divider()
                EditSessionList(model: model)
            }
            if !model.transfers.transfers.isEmpty {
                Divider()
                TransferList(queue: model.transfers)
                    .frame(height: 120)
            }
            if let error = model.lastError {
                Divider()
                Label(error, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.orange)
                    .textSelection(.enabled)
                    .padding(8)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
        .frame(minWidth: 760, minHeight: 460)
        .navigationTitle("Fichiers — \(model.host.name)")
        .toolbar {
            ToolbarItem {
                Toggle(isOn: Binding(
                    get: { model.showsHiddenFiles },
                    set: { model.showsHiddenFiles = $0 }
                )) {
                    Image(systemName: "eye")
                }
                .help("Afficher les fichiers cachés")
            }
        }
        .task { await model.connect() }
        .onDisappear { Task { await model.disconnect() } }
        .alert("Nouveau dossier", isPresented: $isCreatingDirectory) {
            TextField("Nom", text: $newDirectoryName)
            Button("Créer") {
                let name = newDirectoryName
                newDirectoryName = ""
                Task { await model.createRemoteDirectory(named: name) }
            }
            Button("Annuler", role: .cancel) {}
        }
        .alert("Renommer", isPresented: .init(
            get: { renaming != nil }, set: { if !$0 { renaming = nil } }
        )) {
            TextField("Nom", text: $newName)
            Button("Renommer") {
                if let entry = renaming {
                    let name = newName
                    Task { await model.rename(entry, to: name) }
                }
                renaming = nil
            }
            Button("Annuler", role: .cancel) { renaming = nil }
        }
        .confirmationDialog(
            "Supprimer « \(deletionCandidate?.name ?? "") » sur \(model.host.name) ?",
            isPresented: .init(
                get: { deletionCandidate != nil }, set: { if !$0 { deletionCandidate = nil } }
            ),
            presenting: deletionCandidate
        ) { entry in
            Button("Supprimer", role: .destructive) {
                Task { await model.delete(entry) }
            }
        } message: { _ in
            Text("La suppression est définitive : il n'y a pas de corbeille côté serveur.")
        }
    }

    /// Ce que l'inspecteur décrit : l'élément sélectionné seul, distant de préférence.
    ///
    /// À plusieurs, il n'y a rien d'utile à afficher qu'on ne sache déjà par le résumé du pied de
    /// volet — mieux vaut rendre la place au listing.
    private var inspected: FileInspector.Details? {
        if model.remoteSelection.count == 1, let entry = model.selectedRemoteEntries.first {
            return FileInspector.Details(
                name: entry.name,
                path: entry.path,
                location: model.host.name,
                isDirectory: entry.isDirectory,
                isSymlink: entry.isSymlink,
                size: entry.size,
                modified: entry.modified,
                permissions: entry.permissions
            )
        }
        if model.localSelection.count == 1, let entry = model.selectedLocalEntries.first {
            return FileInspector.Details(
                name: entry.name,
                path: entry.path,
                location: "Ce Mac",
                isDirectory: entry.isDirectory,
                isSymlink: false,
                size: entry.size,
                modified: entry.modified,
                permissions: nil
            )
        }
        return nil
    }

    // MARK: - Volet local

    private var localPane: some View {
        VStack(spacing: 0) {
            PaneHeader(
                symbol: "laptopcomputer",
                title: "Ce Mac",
                path: model.localPath,
                up: { model.localParent() }
            )
            List(model.localEntries, selection: $model.localSelection) { entry in
                FileRow(
                    name: entry.name,
                    isDirectory: entry.isDirectory,
                    size: entry.size,
                    modified: entry.modified
                )
                .contentShape(.rect)
                .tag(entry.id)
                .simultaneousGesture(TapGesture(count: 2).onEnded {
                    if entry.isDirectory { model.localPath = entry.path }
                })
                .contextMenu {
                    Button(sendLabel) { send(including: entry.id) }
                    Button("Afficher dans le Finder") {
                        NSWorkspace.shared.activateFileViewerSelecting([URL(filePath: entry.path)])
                    }
                }
            }
            .listStyle(.inset)

            Divider()
            paneFooter(
                selection: model.selectedLocalEntries.map { ($0.name, $0.size, $0.isDirectory) },
                action: sendLabel,
                symbol: "arrow.right",
                isEnabled: !model.localSelection.isEmpty
            ) {
                model.uploadSelection()
            }
        }
        .frame(minWidth: 320)
    }

    private var sendLabel: String { "Envoyer vers \(model.host.name)" }

    /// Le menu contextuel agit sur la sélection quand la ligne cliquée en fait partie, sur elle
    /// seule sinon — c'est ce que fait le Finder, et ce à quoi on s'attend après avoir sélectionné
    /// dix fichiers.
    private func send(including id: String) {
        if !model.localSelection.contains(id) { model.localSelection = [id] }
        model.uploadSelection()
    }

    private func receive(including id: String) {
        if !model.remoteSelection.contains(id) { model.remoteSelection = [id] }
        model.downloadSelection()
    }

    // MARK: - Volet distant

    private var remotePane: some View {
        VStack(spacing: 0) {
            PaneHeader(
                symbol: model.host.symbolName ?? "server.rack",
                title: model.host.name,
                path: model.remotePath,
                isProduction: model.host.isProduction,
                up: { Task { await model.remoteParent() } }
            ) {
                Button {
                    isCreatingDirectory = true
                } label: {
                    Image(systemName: "folder.badge.plus")
                }
                .help("Nouveau dossier")
                Button {
                    Task { await model.reloadRemote() }
                } label: {
                    Image(systemName: "arrow.clockwise")
                }
                .help("Rafraîchir")
            }

            ZStack {
                List(model.remoteEntries, selection: $model.remoteSelection) { entry in
                    FileRow(
                        name: entry.name,
                        isDirectory: entry.isDirectory,
                        isSymlink: entry.isSymlink,
                        size: entry.size,
                        modified: entry.modified,
                        permissions: entry.permissions
                    )
                    .contentShape(.rect)
                    .tag(entry.id)
                    .simultaneousGesture(TapGesture(count: 2).onEnded {
                        Task { await model.openRemote(entry) }
                    })
                    .contextMenu {
                        Button("Modifier localement") { model.edit(entry) }
                        Button("Télécharger ici") { receive(including: entry.id) }
                        Divider()
                        Button("Copier le chemin") {
                            NSPasteboard.general.clearContents()
                            NSPasteboard.general.setString(entry.path, forType: .string)
                        }
                        Button("Renommer…") {
                            newName = entry.name
                            renaming = entry
                        }
                        Button("Supprimer", role: .destructive) { deletionCandidate = entry }
                    }
                }
                .listStyle(.inset)

                if model.isLoading {
                    ProgressView().controlSize(.small)
                }
            }

            Divider()
            paneFooter(
                selection: model.selectedRemoteEntries.map { ($0.name, $0.size, $0.isDirectory) },
                action: "Télécharger ici",
                symbol: "arrow.left",
                isEnabled: !model.remoteSelection.isEmpty
            ) {
                model.downloadSelection()
            }
        }
        .frame(minWidth: 320)
        // Dépôt depuis le Finder : c'est le chemin le plus direct pour envoyer un fichier, et il
        // atterrit dans le dossier affiché — pas dans un dossier deviné.
        .dropDestination(for: URL.self) { urls, _ in
            model.upload(paths: urls.map(\.path))
            return true
        }
    }
}

extension FileBrowserView {
    /// Pied de volet : ce qui est sélectionné, et le bouton qui le copie de l'autre côté.
    ///
    /// Le résumé est là pour qu'on sache ce qu'on s'apprête à transférer sans recompter à l'œil —
    /// et sur un hôte de production, savoir avant de cliquer est le minimum.
    @ViewBuilder
    func paneFooter(
        selection: [(name: String, size: UInt64, isDirectory: Bool)],
        action: String,
        symbol: String,
        isEnabled: Bool,
        perform: @escaping () -> Void
    ) -> some View {
        HStack(spacing: 8) {
            Text(summary(of: selection))
                .font(.caption)
                .foregroundStyle(.secondary)
                .lineLimit(1)
                .truncationMode(.middle)
            Spacer(minLength: 8)
            Button {
                perform()
            } label: {
                Label(action, systemImage: symbol)
            }
            .controlSize(.small)
            .disabled(!isEnabled)
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 5)
    }

    private func summary(of selection: [(name: String, size: UInt64, isDirectory: Bool)]) -> String {
        guard let first = selection.first else { return "Rien de sélectionné" }
        if selection.count == 1 {
            return first.isDirectory
                ? "\(first.name) — dossier"
                : "\(first.name) — \(first.size.formatted(.byteCount(style: .file)))"
        }
        let bytes = selection.filter { !$0.isDirectory }.reduce(UInt64(0)) { $0 + $1.size }
        let folders = selection.filter(\.isDirectory).count
        let files = selection.count - folders
        var parts: [String] = []
        if files > 0 { parts.append("\(files) fichier(s) · \(bytes.formatted(.byteCount(style: .file)))") }
        if folders > 0 { parts.append("\(folders) dossier(s)") }
        return parts.joined(separator: " · ")
    }
}

private struct PaneHeader<Actions: View>: View {
    let symbol: String
    let title: String
    let path: String
    var isProduction = false
    let up: () -> Void
    @ViewBuilder var actions: Actions

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(spacing: 6) {
                Image(systemName: symbol)
                    .foregroundStyle(isProduction ? .red : .secondary)
                Text(title).font(.headline)
                if isProduction {
                    Text("PROD")
                        .font(.system(size: 8, weight: .bold))
                        .foregroundStyle(.red)
                }
                Spacer()
                actions
                Button(action: up) {
                    Image(systemName: "arrow.up")
                }
                .help("Dossier parent")
            }
            .buttonStyle(.borderless)

            Text(path)
                .font(.caption)
                .foregroundStyle(.secondary)
                .lineLimit(1)
                .truncationMode(.head)
                .textSelection(.enabled)
        }
        .padding(8)
        .background(isProduction ? Color.red.opacity(0.08) : Color.clear)
    }
}

extension PaneHeader where Actions == EmptyView {
    init(symbol: String, title: String, path: String, isProduction: Bool = false, up: @escaping () -> Void) {
        self.init(symbol: symbol, title: title, path: path, isProduction: isProduction, up: up) {
            EmptyView()
        }
    }
}

/// Les informations d'un élément sélectionné, en clair.
struct FileInspector: View {
    struct Details: Equatable {
        var name: String
        var path: String
        var location: String
        var isDirectory: Bool
        var isSymlink: Bool
        var size: UInt64
        var modified: Date?
        var permissions: UInt32?
    }

    let details: Details

    var body: some View {
        HStack(alignment: .top, spacing: 16) {
            Image(systemName: symbol)
                .font(.system(size: 22))
                .foregroundStyle(details.isDirectory ? Color.blue : Color.secondary)
                .frame(width: 28)

            VStack(alignment: .leading, spacing: 3) {
                Text(details.name)
                    .font(.callout.weight(.medium))
                    .textSelection(.enabled)
                Text(details.path)
                    .font(.caption.monospaced())
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
                    .lineLimit(nil)
                    .fixedSize(horizontal: false, vertical: true)
            }

            Spacer(minLength: 8)

            VStack(alignment: .trailing, spacing: 3) {
                field("Emplacement", details.location)
                field("Type", kind)
                // La taille exacte compte autant que l'arrondi : « 1,2 Mo » ne dit pas si un
                // transfert s'est terminé, « 1 234 567 octets » si.
                if !details.isDirectory {
                    field("Taille", "\(details.size.formatted(.byteCount(style: .file))) "
                          + "(\(details.size.formatted()) octets)")
                }
                if let modified = details.modified {
                    field("Modifié", modified.formatted(date: .abbreviated, time: .standard))
                }
                if let permissions = details.permissions {
                    field("Droits", "\(Self.rwx(permissions)) · "
                          + String(format: "%04o", permissions & 0o7777))
                }
            }
        }
        .padding(10)
    }

    private func field(_ label: String, _ value: String) -> some View {
        HStack(spacing: 6) {
            Text(label).foregroundStyle(.secondary)
            Text(value).textSelection(.enabled)
        }
        .font(.caption)
    }

    private var symbol: String {
        if details.isSymlink { return "arrow.turn.up.right" }
        return details.isDirectory ? "folder.fill" : "doc.text"
    }

    private var kind: String {
        if details.isSymlink { return "lien symbolique" }
        return details.isDirectory ? "dossier" : "fichier"
    }

    /// Les droits en `rwxr-xr-x`, la forme qu'on lit sans traduire mentalement l'octal.
    static func rwx(_ mode: UInt32) -> String {
        let bits = ["r", "w", "x"]
        return (0..<9).map { index in
            (mode & (1 << (8 - UInt32(index)))) != 0 ? bits[index % 3] : "-"
        }
        .joined()
    }
}

private struct FileRow: View {
    let name: String
    var isDirectory = false
    var isSymlink = false
    var size: UInt64 = 0
    var modified: Date?
    var permissions: UInt32?

    var body: some View {
        HStack(spacing: 8) {
            Image(systemName: symbol)
                .foregroundStyle(isDirectory ? .blue : .secondary)
                .frame(width: 16)
            Text(name)
                .lineLimit(nil)
                .fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 8)
            if let permissions, permissions != 0 {
                Text(String(format: "%o", permissions & 0o7777))
                    .font(.caption2.monospaced())
                    .foregroundStyle(.tertiary)
            }
            if !isDirectory {
                Text(size.formatted(.byteCount(style: .file)))
                    .font(.caption2)
                    .foregroundStyle(.secondary)
            }
            if let modified {
                Text(modified.formatted(.dateTime.day().month(.abbreviated).hour().minute()))
                    .font(.caption2)
                    .foregroundStyle(.tertiary)
                    .frame(width: 96, alignment: .trailing)
            }
        }
    }

    private var symbol: String {
        if isSymlink { return "arrow.turn.up.right" }
        return isDirectory ? "folder.fill" : "doc"
    }
}

private struct TransferList: View {
    let queue: TransferQueue

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Transferts").font(.caption.bold())
                Spacer()
                Button("Effacer les terminés") { queue.clearCompleted() }
                    .buttonStyle(.borderless)
                    .font(.caption)
            }
            .padding(.horizontal, 8)
            .padding(.vertical, 4)

            List(queue.transfers) { transfer in
                HStack(spacing: 8) {
                    Image(systemName: transfer.direction == .upload
                          ? "arrow.up.circle" : "arrow.down.circle")
                    VStack(alignment: .leading, spacing: 2) {
                        Text(transfer.name).font(.caption)
                        Text(transfer.destination)
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                            .lineLimit(nil)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer()
                    switch transfer.state {
                    case .running:
                        ProgressView(value: transfer.progress)
                            .frame(width: 90)
                        Button {
                            queue.cancel(transfer)
                        } label: {
                            Image(systemName: "xmark.circle.fill")
                        }
                        .buttonStyle(.borderless)
                    case .finished:
                        Image(systemName: "checkmark.circle.fill").foregroundStyle(.green)
                    case .cancelled:
                        Text("annulé").font(.caption2).foregroundStyle(.secondary)
                    case let .failed(reason):
                        Image(systemName: "exclamationmark.triangle.fill")
                            .foregroundStyle(.orange)
                            .help(reason)
                    }
                }
            }
            .listStyle(.plain)
        }
    }
}

/// Fichiers ouverts dans l'éditeur du Mac, et l'arbitrage quand le serveur a bougé.
private struct EditSessionList: View {
    let model: FileBrowserModel

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("Édition distante").font(.caption.bold())
                .padding(.horizontal, 8)
                .padding(.vertical, 4)

            ForEach(model.editSessions) { session in
                HStack(spacing: 8) {
                    Image(systemName: "square.and.pencil")
                    Text(session.entry.name).font(.caption)
                    Spacer()
                    status(of: session)
                    Button("Fermer") { model.closeEdit(session) }
                        .buttonStyle(.borderless)
                        .font(.caption)
                }
                .padding(.horizontal, 8)
                .padding(.vertical, 3)
            }
        }
    }

    @ViewBuilder
    private func status(of session: RemoteEditSession) -> some View {
        switch session.state {
        case .editing:
            Text("en cours d'édition").font(.caption2).foregroundStyle(.secondary)
        case .uploading:
            ProgressView().controlSize(.small)
        case let .saved(date):
            Text("enregistré à \(date.formatted(.dateTime.hour().minute().second()))")
                .font(.caption2)
                .foregroundStyle(.secondary)
        case .conflict:
            // Trois issues explicites, aucune par défaut : écraser le travail de quelqu'un
            // d'autre ne doit jamais arriver parce qu'on a cliqué vite.
            HStack(spacing: 6) {
                Text("modifié côté serveur")
                    .font(.caption2)
                    .foregroundStyle(.orange)
                Button("Écraser") { Task { await session.overwrite() } }
                Button("Recharger") { Task { await session.reload() } }
                Button("Copie") { Task { await session.saveAsCopy() } }
            }
            .buttonStyle(.borderless)
            .font(.caption2)
        case let .failed(reason):
            Text(reason)
                .font(.caption2)
                .foregroundStyle(.orange)
                .lineLimit(nil)
                .fixedSize(horizontal: false, vertical: true)
                .textSelection(.enabled)
        }
    }
}
