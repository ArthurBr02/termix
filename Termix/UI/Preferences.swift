import SwiftUI

/// Réglages de l'application.
struct PreferencesView: View {
    let preferences: PreferencesStore

    var body: some View {
        TabView {
            DangerRulesSettings(preferences: preferences)
                .tabItem { Label("Sécurité", systemImage: "exclamationmark.shield") }
        }
        .frame(width: 560, height: 420)
        .task { await preferences.load() }
    }
}

/// Les motifs qui déclenchent une confirmation sur un hôte de production.
struct DangerRulesSettings: View {
    let preferences: PreferencesStore

    @State private var editing: DangerRule?
    @State private var isCreating = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Une commande validée sur un hôte marqué production est comparée à ces motifs. "
                 + "Ailleurs, rien n'est contrôlé.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            List {
                ForEach(preferences.dangerRules) { rule in
                    HStack(spacing: 10) {
                        Toggle("", isOn: Binding(
                            get: { rule.isEnabled },
                            set: { value in
                                Task { await preferences.setEnabled(value, for: rule.id) }
                            }
                        ))
                        .labelsHidden()

                        VStack(alignment: .leading, spacing: 1) {
                            Text(rule.name)
                                .lineLimit(nil)
                                .fixedSize(horizontal: false, vertical: true)
                            Text(rule.pattern)
                                .font(.caption2.monospaced())
                                .foregroundStyle(.secondary)
                                .lineLimit(nil)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                        Spacer(minLength: 0)
                        if rule.isBuiltIn {
                            Text("LIVRÉ")
                                .font(.system(size: 8, weight: .bold))
                                .foregroundStyle(.secondary)
                        }
                    }
                    .contextMenu {
                        Button("Modifier…") { editing = rule }
                        if !rule.isBuiltIn {
                            Button("Supprimer", role: .destructive) {
                                Task { await preferences.delete(rule.id) }
                            }
                        }
                    }
                }
            }

            HStack {
                Button("Nouveau motif…") { isCreating = true }
                Spacer()
                Button("Rétablir les motifs livrés") {
                    Task { await preferences.restoreBuiltInRules() }
                }
            }
        }
        .padding(16)
        .sheet(item: $editing) { rule in
            DangerRuleEditor(existing: rule, preferences: preferences)
        }
        .sheet(isPresented: $isCreating) {
            DangerRuleEditor(existing: nil, preferences: preferences)
        }
    }
}

/// Édition d'un motif, avec essai sur une ligne de commande.
struct DangerRuleEditor: View {
    let existing: DangerRule?
    let preferences: PreferencesStore

    @Environment(\.dismiss) private var dismiss

    @State private var name = ""
    @State private var pattern = ""
    @State private var sample = ""

    /// Le motif est éprouvé sur place : une expression régulière écrite à l'aveugle protège de
    /// travers, et on ne s'en apercevrait que le jour où elle devait servir.
    private var patternError: String? {
        guard !pattern.isEmpty else { return nil }
        do {
            try DangerGuard.validate(pattern: pattern)
            return nil
        } catch {
            return "Expression invalide"
        }
    }

    private var sampleMatches: Bool {
        guard !sample.isEmpty, patternError == nil else { return false }
        let rule = DangerRule(name: name, pattern: pattern)
        return DangerGuard(rules: [rule]).evaluate(sample) != nil
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(existing == nil ? "Nouveau motif" : "Modifier le motif").font(.headline)

            TextField("Nom", text: $name, prompt: Text("Suppression récursive"))
            TextField("Expression régulière", text: $pattern, prompt: Text(#"\brm\s+-rf\b"#))
                .font(.system(.body, design: .monospaced))

            if let patternError {
                Label(patternError, systemImage: "exclamationmark.triangle")
                    .font(.caption)
                    .foregroundStyle(.red)
            }

            VStack(alignment: .leading, spacing: 4) {
                TextField("Essayer sur une commande", text: $sample, prompt: Text("rm -rf /var/log"))
                    .font(.system(.body, design: .monospaced))
                if !sample.isEmpty {
                    Label(
                        sampleMatches ? "Cette commande déclencherait la confirmation"
                                      : "Cette commande passerait sans confirmation",
                        systemImage: sampleMatches ? "checkmark.circle" : "circle"
                    )
                    .font(.caption)
                    .foregroundStyle(sampleMatches ? .orange : .secondary)
                }
            }

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                    .keyboardShortcut(.cancelAction)
                Button("Enregistrer", action: submit)
                    .keyboardShortcut(.defaultAction)
                    .disabled(name.trimmed.isEmpty || pattern.isEmpty || patternError != nil)
            }
        }
        .padding(18)
        .frame(width: 440)
        .onAppear {
            name = existing?.name ?? ""
            pattern = existing?.pattern ?? ""
        }
    }

    private func submit() {
        var rule = existing ?? DangerRule(name: "", pattern: "")
        rule.name = name.trimmed
        rule.pattern = pattern
        Task { await preferences.save(rule) }
        dismiss()
    }
}
