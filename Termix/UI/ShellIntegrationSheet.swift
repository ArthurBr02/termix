import AppKit
import SwiftUI

/// Propose d'installer sur un hôte distant le snippet qui lui fait annoncer son répertoire courant.
///
/// Rien n'est exécuté par Termix. La commande est **insérée dans le terminal sans être validée** :
/// l'utilisateur la lit, la modifie s'il veut, et décide d'appuyer sur Entrée. Sur un serveur qu'on
/// administre, une app ne modifie pas des fichiers d'initialisation dans le dos de son propriétaire.
struct ShellIntegrationSheet: View {
    let hostName: String
    /// Insère du texte dans le pane, sans le valider.
    let insertInPane: (String) -> Void

    @Environment(\.dismiss) private var dismiss
    @State private var didCopy = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Suivi du répertoire sur « \(hostName) »")
                .font(.headline)

            Text("""
            Termix lit le répertoire courant d'un shell **local** directement dans le noyau. Sur un \
            hôte distant, c'est impossible : seul le shell de la machine sait où il est. Le snippet \
            ci-dessous le lui fait annoncer par une séquence OSC 7.
            """)
            .font(.callout)
            .fixedSize(horizontal: false, vertical: true)

            Text("Ce qu'il apporte : le répertoire dans l'en-tête du pane, le retour au bon endroit "
                 + "après une reconnexion, et la cible des dépôts de fichiers à venir.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            GroupBox {
                ScrollView {
                    Text(ShellIntegration.snippet)
                        .font(.system(size: 10, design: .monospaced))
                        .textSelection(.enabled)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(6)
                }
                .frame(height: 190)
            }

            Text("L'installation ajoute ce bloc à \(ShellIntegration.targetFiles.joined(separator: " et ")) "
                 + "après en avoir fait une copie, et remplace un bloc Termix déjà présent au lieu "
                 + "de l'empiler.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack {
                Button(didCopy ? "Copié" : "Copier le snippet") {
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(ShellIntegration.snippet, forType: .string)
                    didCopy = true
                }
                Spacer()
                Button("Fermer", role: .cancel) { dismiss() }
                Button("Insérer la commande") {
                    // Sans retour chariot : la commande s'affiche dans le terminal, prête, et
                    // c'est l'utilisateur qui décide de l'exécuter.
                    insertInPane(ShellIntegration.installCommand())
                    dismiss()
                }
                .keyboardShortcut(.defaultAction)
            }
        }
        .padding(20)
        .frame(width: 560)
    }
}
