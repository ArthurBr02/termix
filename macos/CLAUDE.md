# Termix — macOS

Version principale. Les règles communes aux deux plateformes sont dans le `CLAUDE.md` de la racine ;
ce fichier ne couvre que ce qui est propre à macOS.

## Stack

- Swift 6.3, **mode langage Swift 6** (concurrence stricte activée), macOS 26+ minimum.
- SwiftUI pour l'UI, AppKit pour ce que SwiftUI ne couvre pas (onglets natifs, `NSView` du terminal).
- Une seule dépendance SPM : [SwiftTerm](https://github.com/migueldeicaza/SwiftTerm) — émulateur VT
  (`TerminalView`, `LocalProcessTerminalView`).

## Commandes

Depuis `macos/` :

```sh
xcodebuild -scheme Termix -destination 'platform=macOS' build
xcodebuild -scheme Termix -destination 'platform=macOS' test
xcodebuild -scheme Termix -destination 'platform=macOS' test -only-testing:TermixTests/GridEngineTests
./scripts/run.sh                 # compile et lance en remplaçant l'instance ouverte
```

Prérequis une fois par machine — SwiftTerm embarque un shader Metal, absent d'Xcode par défaut :

```sh
xcodebuild -downloadComponent MetalToolchain
```

Distribution : `DEVELOPMENT_TEAM=XXXXXXXXXX ./scripts/notarize.sh` (archive, signe en Developer ID,
notarise, agrafe). Le projet est signé ad hoc (`CODE_SIGN_IDENTITY = "-"`) pour le développement.

## Organisation du code

```
Termix/
  App/         TermixApp, AppState, WindowController, Commands, Workspace, WorkspaceStore
  Grid/        GridEngine, GridGeometry, GridLayout, GridView, GridDividerView,
               LayoutThumbnail, LayoutStore
  Terminal/    TerminalPaneView, TerminalSession, SessionManager, TermixTerminalView,
               ProcessDirectory, OSC7Parser, PaneNotices, PaneToastView, InputBroadcaster,
               TypedLine, DangerGuard
  SSH/         TermixHost, SSHCommandBuilder, HostStore, ControlChannel, ControlSocket,
               ShellIntegration
  SFTP/        SFTPWire, SFTPTransport, SFTPService, FileBrowserView, FileBrowserModel,
               TransferQueue, RemoteEditSession
  Snippets/    Snippet, SnippetTemplate, SnippetStore
  Cron/        CronExpression, CrontabDocument, CronService, CronHistoryStore,
               SchedulerModel, SchedulerView, EntryEditor
  UI/          RootView, SidebarView, CommandPalette, HostEditor, SnippetEditor, Preferences,
               ConfirmationSheets, DropDestinationSheet, ShellIntegrationSheet, ConfigImportSheet
  Support/     JSONStore, PreferencesStore, ProcessRunner, FuzzyMatch, AppLogger,
               ConfigArchive, ConfigTransfer
TermixTests/
```

Les types purs (règle 6 de la racine) n'ont **ni `import SwiftUI` ni `import AppKit`**.

## Conventions propres à Swift

- **Concurrence** : l'UI et tout ce qui touche `TerminalView` sont `@MainActor`. La lecture des PTY,
  les transferts SFTP et le parsing vivent dans des `actor` ou des fonctions `async` isolées. Ne pas
  contourner un avertissement de concurrence par `@unchecked Sendable` ou `nonisolated(unsafe)` —
  corriger le découpage.
- **Erreurs** : `throws` avec des erreurs typées et un `description` présentable. Pas de `try!`, pas
  de `fatalError` sur un chemin atteignable, pas de force unwrap hors tests.
- **Tests** : swift-testing.

## Pièges macOS

- **Surcharger SwiftTerm** : `keyDown` et `becomeFirstResponder` sont `public override`, donc
  inaccessibles hors module. Pour la saisie, le point d'entrée est
  `LocalProcessTerminalView.send(source:data:)`, qui est `open` — c'est le point de passage unique
  de tout ce qui va vers le processus, et donc l'accroche d'`InputBroadcaster` et de `DangerGuard`.
- **Onglets natifs sous SwiftUI** : support partiel, `NSWindow.tabbingMode` / `tabbingIdentifier`
  posés via un `NSViewRepresentable` fantôme (`WindowController`).
- **Groupes de menus SwiftUI** : `CommandGroup(after: .saveItem)` ne produit rien ici — Termix n'est
  pas une app à documents, ce groupe est vide et son contenu est jeté sans avertissement. Une entrée
  de menu se vérifie sur l'app lancée (l'API d'accessibilité suffit), pas au compilateur.
- **Rendu SwiftTerm en CoreText** : mesuré à 8 panes actifs en J1, throttling jugé inutile.
- **Dates `Codable`** : sans `dateEncodingStrategy` explicite, `Date` part en secondes depuis 2001.
  La stratégie ISO-8601 de `JSONStore` est ce qui rend les fichiers lisibles par la version Linux —
  ne pas la retirer.
