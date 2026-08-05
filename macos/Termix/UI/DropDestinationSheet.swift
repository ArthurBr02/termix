import SwiftUI

/// Où déposer des fichiers sur un hôte dont on ignore le répertoire courant.
///
/// Le pane n'a pas reçu d'OSC 7 : son shell distant n'a pas l'intégration Termix. Deviner
/// « probablement le home » et se tromper d'un serveur de production n'est pas une option.
struct DropDestinationSheet: View {
    let drop: AppState.PendingDrop
    let confirm: (AppState.PendingDrop) -> Void

    @Environment(\.dismiss) private var dismiss
    @State private var destination: String = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Envoyer vers \(drop.hostName)").font(.headline)
            Text("Ce pane n'annonce pas son répertoire courant : installez l'intégration shell "
                 + "pour qu'il le fasse, ou indiquez la destination.")
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            TextField("Répertoire distant", text: $destination, prompt: Text("/srv/app"))
                .textFieldStyle(.roundedBorder)

            VStack(alignment: .leading, spacing: 2) {
                ForEach(drop.paths, id: \.self) { path in
                    Label((path as NSString).lastPathComponent, systemImage: "doc")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
            }

            HStack {
                Spacer()
                Button("Annuler", role: .cancel) { dismiss() }
                Button("Envoyer") {
                    var confirmed = drop
                    confirmed.destination = destination
                    confirm(confirmed)
                    dismiss()
                }
                .keyboardShortcut(.defaultAction)
                .disabled(destination.trimmingCharacters(in: .whitespaces).isEmpty)
            }
        }
        .padding(18)
        .frame(width: 400)
        .onAppear { destination = drop.destination == "." ? "" : drop.destination }
    }
}
