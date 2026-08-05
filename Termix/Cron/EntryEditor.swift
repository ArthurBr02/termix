import SwiftUI

/// Édition d'une tâche : l'horaire, l'utilisateur le cas échéant, et la commande.
struct EntryEditor: View {
    let draft: EntryDraft
    let model: SchedulerModel
    let submit: (String) -> Void

    @Environment(\.dismiss) private var dismiss

    @State private var schedule = ""
    @State private var user = ""
    @State private var command = ""

    private var expression: CronExpression? { try? CronExpression.parse(schedule) }

    private var scheduleError: String? {
        do {
            _ = try CronExpression.parse(schedule)
            return nil
        } catch let error as CronExpressionError {
            return error.description
        } catch {
            return String(describing: error)
        }
    }

    /// Ce qui partira dans le fichier, dialecte compris.
    private var line: String {
        switch draft.branch.dialect {
        case .user: "\(schedule) \(command)"
        case .system: "\(schedule) \(user.isEmpty ? "root" : user) \(command)"
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(draft.rowID == nil ? "Nouvelle tâche" : "Modifier la tâche").font(.headline)

            schedulePicker

            VStack(alignment: .leading, spacing: 4) {
                TextField("Horaire", text: $schedule, prompt: Text("0 4 * * *"))
                    .font(.system(.body, design: .monospaced))
                if let scheduleError {
                    Label(scheduleError, systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.red)
                } else if let expression {
                    Text(expression.humanDescription)
                        .font(.callout)
                        .foregroundStyle(.secondary)
                }
            }

            if draft.branch.dialect == .system {
                TextField("Utilisateur", text: $user, prompt: Text("root"))
            }

            VStack(alignment: .leading, spacing: 4) {
                Text("Commande").font(.callout.weight(.medium))
                TextEditor(text: $command)
                    .font(.system(.body, design: .monospaced))
                    .frame(height: 70)
                    .overlay {
                        RoundedRectangle(cornerRadius: 4)
                            .strokeBorder(Color(nsColor: .separatorColor))
                    }
            }

            occurrences

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button("Enregistrer") { submit(line) }
                    .keyboardShortcut(.defaultAction)
                    .disabled(scheduleError != nil || command.trimmed.isEmpty)
            }
        }
        .padding(18)
        .frame(width: 520)
        .onAppear {
            schedule = draft.schedule
            user = draft.user ?? ""
            command = draft.command
        }
    }

    /// Les formes courantes, pour ne pas avoir à retenir la syntaxe.
    private static let presets: [(String, String)] = [
        ("Toutes les 5 minutes", "*/5 * * * *"),
        ("Toutes les heures", "0 * * * *"),
        ("Chaque nuit à 4 h", "0 4 * * *"),
        ("Chaque lundi à 9 h", "0 9 * * MON"),
        ("Le 1er de chaque mois", "0 0 1 * *"),
        ("Au démarrage", "@reboot"),
    ]

    private var schedulePicker: some View {
        Menu("Formes courantes") {
            ForEach(Self.presets, id: \.1) { preset in
                Button("\(preset.0) — \(preset.1)") { schedule = preset.1 }
            }
        }
        .fixedSize()
    }

    /// Sans le fuseau écrit en toutes lettres, « 03:15 » est un mensonge sur une machine en UTC.
    @ViewBuilder
    private var occurrences: some View {
        if let expression, !expression.isRebootOnly {
            let dates = expression.next(after: Date(), in: model.timeZone, count: 5)
            VStack(alignment: .leading, spacing: 3) {
                Text("Cinq prochaines exécutions · \(model.timeZoneLabel)")
                    .font(.caption.weight(.medium))
                if dates.isEmpty {
                    Text("Aucune : cette date n'arrive jamais.")
                        .font(.caption)
                        .foregroundStyle(.orange)
                } else {
                    ForEach(dates, id: \.self) { date in
                        Text(model.formatted(date))
                            .font(.caption.monospaced())
                            .foregroundStyle(.secondary)
                    }
                }
            }
        } else if expression?.isRebootOnly == true {
            Text("Aucune date : la tâche part au démarrage de la machine.")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
    }
}

/// Les versions précédentes d'un fichier, telles que Termix les a gardées avant de l'écraser.
struct HistorySheet: View {
    let model: SchedulerModel
    let restore: (CronHistoryEntry) -> Void

    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Versions précédentes").font(.headline)
            Text("Gardées par Termix seulement, jamais sur le serveur. Restaurer un fichier root "
                 + "suppose que le ticket sudo soit encore valide.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            List(model.versions()) { entry in
                HStack {
                    VStack(alignment: .leading, spacing: 1) {
                        Text(model.formatted(entry.savedAt)).font(.callout)
                        Text("\(entry.content.count) octets")
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    Button("Restaurer") { restore(entry) }
                        .controlSize(.small)
                }
            }
            .frame(height: 220)

            HStack {
                Spacer()
                Button("Fermer", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
            }
        }
        .padding(18)
        .frame(width: 420)
    }
}

/// Confirmation unique avant d'écrire sur une machine de production.
struct ProductionWriteSheet: View {
    let host: TermixHost
    let summary: String
    let confirm: () -> Void
    let cancel: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Label("Hôte de production", systemImage: "exclamationmark.triangle.fill")
                .font(.headline)
                .foregroundStyle(.red)
            Text("Sur **\(host.name)**, Termix va \(summary).")
                .font(.callout)
                .fixedSize(horizontal: false, vertical: true)
            Text("cron relira le fichier dans la minute.")
                .font(.caption)
                .foregroundStyle(.secondary)

            HStack {
                Spacer()
                Button("Annuler", role: .cancel, action: cancel)
                    .keyboardShortcut(.cancelAction)
                Button("Écrire", role: .destructive, action: confirm)
            }
        }
        .padding(18)
        .frame(width: 420)
    }
}
