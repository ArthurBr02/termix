import SwiftUI

/// Création et modification d'un snippet.
struct SnippetEditor: View {
    /// `nil` pour une création.
    let existing: Snippet?
    let snippets: SnippetStore

    @Environment(\.dismiss) private var dismiss

    @State private var name = ""
    @State private var body_ = ""
    @State private var note = ""
    @State private var sendsImmediately = false

    private var isCreating: Bool { existing == nil }
    private var variables: [String] { SnippetTemplate.variables(in: body_) }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(isCreating ? "Nouveau snippet" : "Modifier le snippet").font(.headline)

            TextField("Nom", text: $name, prompt: Text("Redémarrer le serveur web"))

            VStack(alignment: .leading, spacing: 4) {
                Text("Commande").font(.callout.weight(.medium))
                TextEditor(text: $body_)
                    .font(.system(.body, design: .monospaced))
                    .frame(height: 90)
                    .overlay {
                        RoundedRectangle(cornerRadius: 4)
                            .strokeBorder(Color(nsColor: .separatorColor))
                    }
                Text("Un `{{nom}}` devient un champ à remplir au moment de l'envoi.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }

            if !variables.isEmpty {
                HStack(spacing: 6) {
                    Image(systemName: "curlybraces").foregroundStyle(.secondary)
                    Text(variables.joined(separator: " · "))
                        .font(.caption.monospaced())
                }
            }

            TextField("Note", text: $note, prompt: Text("Facultatif"))

            // Décoché par défaut : un snippet se relit avant de partir, surtout vers plusieurs
            // machines. Cocher est une décision, pas un réglage qu'on subit.
            Toggle("Valider tout de suite après l'envoi", isOn: $sendsImmediately)

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button(isCreating ? "Créer" : "Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(name.trimmed.isEmpty || body_.trimmed.isEmpty)
            }
        }
        .padding(18)
        .frame(width: 460)
        .onAppear {
            name = existing?.name ?? ""
            body_ = existing?.body ?? ""
            note = existing?.note ?? ""
            sendsImmediately = existing?.sendsImmediately ?? false
        }
    }

    private func submit() {
        let snippet = Snippet(
            id: existing?.id ?? UUID(),
            name: name.trimmed,
            body: body_.trimmed,
            note: note.trimmed.isEmpty ? nil : note.trimmed,
            sendsImmediately: sendsImmediately
        )
        Task { await snippets.save(snippet) }
        dismiss()
    }
}

extension String {
    var trimmed: String { trimmingCharacters(in: .whitespacesAndNewlines) }
}

/// Cible de l'éditeur. `nil` veut dire « création », pas « feuille fermée ».
struct SnippetEditorTarget: Identifiable {
    let snippet: Snippet?
    var id: String { snippet?.id.uuidString ?? "#nouveau" }
}

/// Saisie des variables et choix de la destination, juste avant l'envoi.
struct SnippetRunSheet: View {
    let snippet: Snippet
    let state: AppState
    let run: (Snippet, [String: String], AppState.SnippetDestination) -> Void
    let cancel: () -> Void

    @State private var values: [String: String] = [:]
    @State private var destination: AppState.SnippetDestination = .focused

    private var rendered: String { SnippetTemplate.render(snippet.body, with: values) }
    private var targetCount: Int { state.cells(for: destination).count }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(snippet.name).font(.headline)
            if let note = snippet.note {
                Text(note).font(.caption).foregroundStyle(.secondary)
            }

            ForEach(snippet.variables, id: \.self) { variable in
                TextField(
                    variable,
                    text: Binding(
                        get: { values[variable] ?? "" },
                        set: { values[variable] = $0 }
                    )
                )
            }

            // La commande finale est montrée telle qu'elle partira : c'est la dernière occasion
            // de voir qu'une variable est restée vide.
            Text(rendered)
                .font(.system(.callout, design: .monospaced))
                .textSelection(.enabled)
                .padding(8)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(Color(nsColor: .textBackgroundColor))
                .clipShape(.rect(cornerRadius: 6))

            Picker("Envoyer vers", selection: $destination) {
                ForEach(AppState.SnippetDestination.allCases) { option in
                    Text(option.label).tag(option)
                }
            }
            .disabled(!state.broadcaster.isActive && destination == .broadcastGroup)

            HStack {
                Text(targetCount == 1 ? "1 pane visé" : "\(targetCount) panes visés")
                    .font(.caption)
                    .foregroundStyle(targetCount == 0 ? .red : .secondary)
                Spacer()
                Button("Annuler", role: .cancel, action: cancel)
                    .keyboardShortcut(.cancelAction)
                Button(snippet.sendsImmediately ? "Exécuter" : "Insérer") {
                    run(snippet, values, destination)
                }
                .keyboardShortcut(.defaultAction)
                .disabled(targetCount == 0)
            }
        }
        .padding(18)
        .frame(width: 460)
    }
}
