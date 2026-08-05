import AppKit
import SwiftUI

/// Résumé d'un import avant application. Rien n'est écrit tant que l'utilisateur n'a pas validé.
struct ConfigImportSheet: View {
    let archive: ConfigArchive
    let current: ConfigArchive.Documents
    let transfer: ConfigTransfer
    /// Hôtes actuellement branchés à un pane. `nil` depuis les Préférences, qui n'ont pas de vue
    /// sur les fenêtres ouvertes : on avertit alors sans chiffrer.
    let liveHostIDs: Set<UUID>?

    @Environment(\.dismiss) private var dismiss
    @State private var mode: ConfigArchive.ImportMode = .merge

    private var summary: ConfigArchive.Summary {
        archive.summary(against: current, mode: mode)
    }

    private var disappearing: Set<UUID> {
        mode == .replace ? archive.disappearingHostIDs(against: current) : []
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Importer une configuration").font(.headline)

            Text("Export du \(archive.exportedAt.formatted(date: .abbreviated, time: .shortened)).")
                .font(.callout)
                .foregroundStyle(.secondary)

            Picker("Mode", selection: $mode) {
                ForEach(ConfigArchive.ImportMode.allCases, id: \.self) { mode in
                    Text(mode.label).tag(mode)
                }
            }
            .pickerStyle(.segmented)
            .labelsHidden()

            Text(mode == .merge
                 ? "Les fiches de même identifiant sont mises à jour, les nouvelles ajoutées. "
                   + "Rien n'est supprimé."
                 : "Le contenu actuel est remplacé par celui de l'export.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            Grid(alignment: .leading, horizontalSpacing: 14, verticalSpacing: 4) {
                GridRow {
                    Text("").gridColumnAlignment(.leading)
                    Text("ajouts").gridColumnAlignment(.trailing)
                    Text("mises à jour").gridColumnAlignment(.trailing)
                    if mode == .replace { Text("retraits").gridColumnAlignment(.trailing) }
                }
                .font(.caption2)
                .foregroundStyle(.tertiary)

                ForEach(summary.lines) { line in
                    GridRow {
                        Text(line.label)
                        Text("\(line.added)")
                        Text("\(line.updated)")
                        if mode == .replace {
                            Text("\(line.removed)")
                                .foregroundStyle(line.removed > 0 ? Color.orange : Color.secondary)
                        }
                    }
                    .font(.callout)
                }
            }

            if summary.mergesPreferences {
                Text(mode == .merge
                     ? "Les préférences sont fusionnées règle par règle."
                     : "Les préférences sont remplacées.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }

            if mode == .replace {
                let orphaned = liveHostIDs.map { disappearing.intersection($0).count }
                Label(orphanWarning(orphaned),
                      systemImage: orphaned == 0 ? "checkmark.circle" : "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(orphaned == 0 ? Color.secondary : Color.orange)
                    .fixedSize(horizontal: false, vertical: true)
            }

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button(mode.label) {
                    Task { await transfer.apply(archive, mode: mode) }
                    dismiss()
                }
                .keyboardShortcut(.defaultAction)
            }
        }
        .padding(20)
        .frame(width: 460)
    }

    private func orphanWarning(_ orphaned: Int?) -> String {
        switch orphaned {
        case .none:
            "Les panes connectés à un hôte supprimé perdront leur fiche. Leur session ssh continue "
                + "de tourner et reste réassignable."
        case 0:
            "Aucun pane ouvert n'est concerné."
        case let count?:
            "\(count) pane(s) ouvert(s) perdront leur fiche d'hôte. Leur session ssh continue de "
                + "tourner et reste réassignable."
        }
    }
}

/// Panneaux d'export et d'import. Regroupés ici pour que le menu Fichier et l'onglet « Données »
/// déclenchent rigoureusement la même chose.
@MainActor
enum ConfigPanels {
    static func exportPanel(_ transfer: ConfigTransfer) {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = ConfigTransfer.defaultFilename()
        panel.allowedContentTypes = [.json]
        panel.message = "Hôtes, snippets, dispositions, workspaces, préférences et historique cron."
        guard panel.runModal() == .OK, let url = panel.url else { return }
        Task { await transfer.write(to: url) }
    }

    /// Renvoie l'archive lue, ou présente l'erreur et renvoie `nil`. Rien n'est appliqué ici.
    static func pickArchive() -> ConfigArchive? {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.json]
        panel.allowsMultipleSelection = false
        panel.message = "Choisissez un export de configuration Termix."
        guard panel.runModal() == .OK, let url = panel.url else { return nil }
        do {
            return try ConfigArchive.decoded(from: Data(contentsOf: url))
        } catch let error as ConfigArchive.ArchiveError {
            present(error.description)
        } catch {
            present(ConfigArchive.ArchiveError.unreadable(
                reason: error.localizedDescription
            ).description)
        }
        return nil
    }

    private static func present(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "Import impossible"
        alert.informativeText = message
        alert.alertStyle = .warning
        alert.runModal()
    }
}
