import SwiftUI

/// Un pane : son en-tête et son terminal, ou un lanceur si la cellule a été vidée.
struct TerminalPaneView: View {
    let cell: GridCell
    let state: AppState
    let hosts: HostStore

    @Environment(\.openWindow) private var openWindow

    private var session: TerminalSession? { state.sessions[cell.id] }
    private var isFocused: Bool { state.focusedCell == cell.id }
    private var isReconnecting: Bool { state.reconnecting.contains(cell.id) }

    /// Un hôte marqué production reste identifiable en permanence, pas seulement au moment de
    /// taper une commande dangereuse.
    private var isProduction: Bool {
        guard let hostID = session?.kind.target?.hostID else { return false }
        return hosts[hostID]?.isProduction ?? false
    }

    /// Ce pane reçoit ce qui est tapé dans les autres du groupe.
    private var isBroadcasting: Bool { state.broadcaster.contains(cell.id) }

    private var borderColor: Color {
        if isProduction { return .red }
        if isBroadcasting { return .orange }
        return isFocused ? .accentColor : Color(nsColor: .separatorColor)
    }

    var body: some View {
        VStack(spacing: 0) {
            // Bandeau plutôt qu'une simple icône : la question « où part ce que je tape ? » doit
            // se répondre d'un coup d'œil, sans lire l'en-tête pane par pane.
            if isBroadcasting {
                Text("ÉCOUTE — la saisie est diffusée · Échap pour sortir")
                    .font(.system(size: 9, weight: .bold))
                    .foregroundStyle(.black)
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 2)
                    .background(.orange)
            }
            header
            Divider()
            content
        }
        .background(Color(nsColor: .textBackgroundColor))
        .overlay(alignment: .bottom) {
            PaneToastStack(cellID: cell.id, state: state)
        }
        .clipShape(.rect(cornerRadius: 6))
        .overlay {
            RoundedRectangle(cornerRadius: 6)
                .strokeBorder(
                    isDropTargeted ? Color.accentColor : borderColor,
                    lineWidth: isDropTargeted ? 3 : (isFocused || isProduction ? 2 : 1)
                )
        }
        .dropDestination(for: URL.self) { urls, _ in
            guard session?.isRemote == true else { return false }
            // Différé d'un tour de boucle : ouvrir une feuille depuis le rappel de dépôt revient à
            // la présenter pendant qu'AppKit démonte encore la session de glisser.
            let paths = urls.map(\.path)
            DispatchQueue.main.async { state.drop(paths: paths, onto: cell.id) }
            return true
        } isTargeted: { targeted in
            isDropTargeted = targeted && session?.isRemote == true
        }
    }

    @State private var isDropTargeted = false

    // MARK: - En-tête

    private var header: some View {
        HStack(spacing: 6) {
            if let session, session.isRemote {
                Image(systemName: isProduction ? "exclamationmark.triangle.fill" : "network")
                    .font(.system(size: 9))
                    .foregroundStyle(isProduction ? .red : .secondary)
            }

            Text(session?.displayTitle ?? "cellule vide")
                .font(.system(size: 11, weight: .medium))
                .lineLimit(1)
                .truncationMode(.head)
                .foregroundStyle(isFocused ? .primary : .secondary)
                .help(session?.displayPath ?? "")

            if isProduction {
                Text("PRODUCTION")
                    .font(.system(size: 9, weight: .bold))
                    .foregroundStyle(.red)
            }

            if isReconnecting {
                Button("Reconnecter maintenant") { state.reconnectNow(cell.id) }
                    .buttonStyle(.plain)
                    .font(.system(size: 9))
                    .foregroundStyle(.orange)
                Button {
                    state.cancelReconnect(cell.id)
                } label: {
                    Image(systemName: "xmark.circle").font(.system(size: 9))
                }
                .buttonStyle(.plain)
                .foregroundStyle(.orange)
                .help("Annuler la reconnexion")
            } else if case .exited = session?.state {
                Text("terminé")
                    .font(.system(size: 10))
                    .foregroundStyle(.orange)
            }

            Spacer(minLength: 4)

            if state.isZoomed {
                Image(systemName: "arrow.down.right.and.arrow.up.left")
                    .font(.system(size: 9))
                    .foregroundStyle(.secondary)
                    .help("Pane zoomé — Cmd+Entrée pour revenir à la grille")
            }

            // La cible vient de `PaneKind`, jamais du contenu du pane : un `ssh` tapé à la main
            // dans un pane local reste local. Éditer la crontab d'une machine en croyant éditer
            // celle d'une autre est le pire scénario de cette fonctionnalité.
            if let hostID = session?.kind.target?.hostID {
                paneButton(
                    "clock",
                    help: "Tâches planifiées de \(hosts[hostID]?.name ?? "cet hôte")"
                ) {
                    openWindow(id: SchedulerWindow.identifier, value: hostID)
                }
            } else if session != nil {
                paneButton(
                    "clock",
                    help: "Les tâches planifiées ne s'ouvrent que sur un pane connecté à un hôte "
                        + "de Termix",
                    tint: Color.secondary.opacity(0.4)
                ) {}
                .disabled(true)
            }

            if session != nil {
                paneButton(
                    isBroadcasting
                        ? "antenna.radiowaves.left.and.right"
                        : "antenna.radiowaves.left.and.right.slash",
                    help: isBroadcasting
                        ? "Retirer ce pane du groupe d'écoute — il ne recevra plus la saisie diffusée"
                        : "Mettre ce pane en écoute : il recevra ce qui est tapé dans les autres panes du groupe",
                    tint: isBroadcasting ? .orange : .secondary
                ) {
                    state.toggleBroadcast(cell.id)
                }
            }

            paneButton(
                "rectangle.split.2x1",
                help: "Scinder verticalement — un nouveau pane à droite (Cmd+D)"
            ) {
                state.split(cell.id, axis: .columns)
            }
            paneButton(
                "rectangle.split.1x2",
                help: "Scinder horizontalement — un nouveau pane en dessous (Cmd+Maj+D)"
            ) {
                state.split(cell.id, axis: .rows)
            }
            paneButton("xmark", help: "Fermer le pane et couper sa session (Cmd+W)") {
                state.close(cell.id)
            }
        }
        .padding(.horizontal, 8)
        .frame(height: 24)
        .background(headerBackground)
        .contentShape(.rect)
        // Sur l'en-tête seulement : dans le terminal, un tap de SwiftUI volerait le clic à
        // SwiftTerm et casserait la sélection de texte. Le focus y passe par `mouseDown`.
        .onTapGesture { state.focus(cell.id) }
    }

    private var headerBackground: Color {
        if isProduction { return .red.opacity(isFocused ? 0.22 : 0.12) }
        return isFocused ? Color.accentColor.opacity(0.12) : Color(nsColor: .windowBackgroundColor)
    }

    /// Bouton d'en-tête, avec son infobulle.
    ///
    /// L'infobulle est posée sur l'image autant que sur le bouton : sur un bouton `.plain`, la
    /// zone de survol est celle du contenu, et sans `contentShape` les quelques points de marge
    /// autour du glyphe ne déclenchent rien.
    private func paneButton(
        _ symbol: String, help: String, tint: Color = .secondary, action: @escaping () -> Void
    ) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: 9, weight: .semibold))
                .frame(width: 16, height: 16)
                .contentShape(.rect)
                .help(help)
        }
        .buttonStyle(.plain)
        .foregroundStyle(tint)
        .help(help)
    }

    // MARK: - Contenu

    @ViewBuilder
    private var content: some View {
        if let session {
            TerminalHostView(session: session)
                // Sans identité, SwiftUI reconnaît le même représentable à la même place et se
                // contente d'appeler `updateNSView` : la `NSView` de l'ancienne session reste à
                // l'écran, morte, pendant que la nouvelle écrit dans le vide. Symptôme trompeur —
                // le terminal affiche bien un prompt, mais n'accepte plus rien.
                .id(session.id)
        } else if state.orphans[cell.id] != nil {
            orphan
        } else {
            launcher
        }
    }

    /// Cellule dont l'hôte enregistré a disparu depuis.
    ///
    /// Ni crash, ni suppression silencieuse, ni repli discret sur un shell local : on dit ce qui
    /// manque et on laisse choisir.
    private var orphan: some View {
        VStack(spacing: 10) {
            Image(systemName: "questionmark.folder")
                .font(.system(size: 22))
                .foregroundStyle(.orange)
            Text("Hôte introuvable")
                .font(.callout.weight(.medium))
            Text("Ce pane pointait sur un hôte qui n'existe plus.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)

            HStack(spacing: 8) {
                if !hosts.hosts.isEmpty {
                    Menu("Réassigner à…") {
                        hostMenuContent { state.reassignOrphan(cell.id, to: $0) }
                    }
                    .menuStyle(.borderlessButton)
                    .fixedSize()
                    .controlSize(.small)
                }
                Button("Shell local") { state.abandonOrphan(cell.id) }
                    .controlSize(.small)
            }
        }
        .padding()
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// Cellule vidée par une fermeture que la géométrie n'a pas permis d'absorber.
    private var launcher: some View {
        VStack(spacing: 10) {
            Image(systemName: "terminal")
                .font(.system(size: 22))
                .foregroundStyle(.tertiary)
            Button("Nouveau shell local") {
                state.startShell(in: cell.id)
                state.focus(cell.id)
            }
            .controlSize(.small)

            if !hosts.hosts.isEmpty {
                Menu("Se connecter à…") {
                    hostMenuContent { state.openHost($0, in: cell.id) }
                }
                .menuStyle(.borderlessButton)
                .fixedSize()
                .controlSize(.small)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// Plat tant que rien n'est rangé, en sous-menus dès qu'une catégorie existe.
    @ViewBuilder
    private func hostMenuContent(_ select: @escaping (UUID) -> Void) -> some View {
        if hosts.categories.isEmpty {
            ForEach(hosts.hosts) { host in
                Button(host.name) { select(host.id) }
            }
        } else {
            ForEach(hosts.categories, id: \.self) { category in
                Menu(category) {
                    ForEach(hosts.hosts(in: category)) { host in
                        Button(host.name) { select(host.id) }
                    }
                }
            }
            let loose = hosts.hosts(in: nil)
            if !loose.isEmpty {
                Divider()
                ForEach(loose) { host in
                    Button(host.name) { select(host.id) }
                }
            }
        }
    }
}

/// Insère la `NSView` de SwiftTerm dans la hiérarchie SwiftUI.
///
/// La vue vient de la session et n'est jamais recréée ici : c'est ce qui fait survivre le processus
/// aux reconstructions de l'arbre SwiftUI.
private struct TerminalHostView: NSViewRepresentable {
    let session: TerminalSession

    func makeNSView(context: Context) -> TermixTerminalView {
        session.view
    }

    func updateNSView(_ view: TermixTerminalView, context: Context) {}
}
