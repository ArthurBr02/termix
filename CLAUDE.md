# Termix

App macOS native (Swift/SwiftUI) : plusieurs terminaux dans une grille malléable, gestion d'hôtes
SSH autonome (sans rapport avec `~/.ssh/config`), et navigateur SFTP avec édition distante.

## Documents de référence

| Fichier | Rôle |
|---|---|
| `specs/idee.md` | Intention d'origine. Ne pas modifier. |
| `specs/PLAN_INITIAL.md` | Décisions d'architecture, modèle de données, jalons, risques. **Source de vérité pour le quoi et le pourquoi.** |
| `specs/progress.md` | Avancement, journal des décisions prises en cours de route. **À mettre à jour en fin de chaque tâche.** |

Avant de commencer une tâche, lire la section du jalon concerné dans `PLAN_INITIAL.md`. Toute
décision qui s'en écarte se consigne dans `progress.md` avec sa raison.

## Stack

- Swift 6.3, **mode langage Swift 6** (concurrence stricte activée), macOS 26+ minimum.
- SwiftUI pour l'UI, AppKit pour ce que SwiftUI ne couvre pas (onglets natifs, `NSView` du terminal).
- Une seule dépendance SPM : [SwiftTerm](https://github.com/migueldeicaza/SwiftTerm) — émulateur VT
  (`TerminalView`, `LocalProcessTerminalView`).
- **Tout ce qui touche à SSH passe par `/usr/bin/ssh`**, terminal comme SFTP. Le SFTP ouvre le
  sous-système (`ssh -s hôte sftp`) sur la connexion multiplexée que le terminal a déjà établie, et
  Termix parle le protocole SFTP v3 lui-même (`SFTPWire`). Termix ne lit donc aucune clé privée et
  ne manipule aucun secret : agent, clé matérielle, 2FA, `ProxyCommand` et rebonds fonctionnent
  parce que c'est `ssh` qui s'en charge. Citadel a été retiré — voir le journal de J3.

## Commandes

```sh
xcodebuild -scheme Termix -destination 'platform=macOS' build
xcodebuild -scheme Termix -destination 'platform=macOS' test
xcodebuild -scheme Termix -destination 'platform=macOS' test -only-testing:TermixTests/GridEngineTests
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
  App/         TermixApp, AppState, WindowController, Commands
  Grid/        GridEngine, GridView, GridDividerView, LayoutThumbnail
  Terminal/    TerminalPaneView, TerminalSession, SessionManager, TermixTerminalView,
               ProcessDirectory, OSC7Parser, PaneNotices, InputBroadcaster, TypedLine, DangerGuard
  SSH/         TermixHost, SSHCommandBuilder, HostStore, ControlChannel, ControlSocket
  SFTP/        SFTPWire, SFTPTransport, SFTPService, FileBrowserView, TransferQueue,
               RemoteEditSession
  Snippets/    Snippet, SnippetTemplate, SnippetStore
  Cron/        CronExpression, CrontabDocument, CronService, CronHistoryStore,
               SchedulerModel, SchedulerView, EntryEditor
  UI/          RootView, SidebarView, CommandPalette, HostEditor, SnippetEditor, Preferences
  Support/     JSONStore, PreferencesStore, ProcessRunner, FuzzyMatch, AppLogger
Tests/
```

`GridEngine`, `SSHCommandBuilder`, `OSC7Parser`, `SFTPWire`, `DangerGuard`, `TypedLine`,
`SnippetTemplate`, `FuzzyMatch`, `CronExpression` et `CrontabDocument` sont des **types purs, sans
import SwiftUI ni AppKit**. C'est ce
qui les rend testables unitairement — ne pas y faire fuiter d'UI.

## Règles non négociables

1. **`~/.ssh/config` n'est ni lu ni écrit.** Les hôtes de Termix sont un concept à part, rangé dans
   `hosts.json`. La connexion passe les options en clair sur la ligne de commande de `ssh`.
   Corollaire : toute valeur de fiche finissant dans cette ligne de commande est validée par
   `SSHCommandBuilder` — une valeur commençant par `-` serait relue par `ssh` comme une option.
2. **Aucun secret hors Keychain.** Passphrases et mots de passe ne transitent pas par les JSON, les
   logs, ni les messages d'erreur.
3. **Pas d'entitlement `app-sandbox`.** La distribution est Developer ID ; le sandbox casserait
   l'accès aux clés SSH, au socket ssh-agent et au `fork/exec` du PTY.
4. **Les invariants de grille sont vérifiés après chaque mutation.** Toute opération de `GridEngine`
   passe par `validate` en tests : pas de recouvrement, couverture totale, fractions sommant à 1.
5. **Pas de nouvelle dépendance** sans l'avoir justifiée dans `progress.md`.
6. Fais des commits réguliers pour avoir un vrai historique du code

## Conventions

- **Concurrence** : l'UI et tout ce qui touche `TerminalView` sont `@MainActor`. La lecture des PTY,
  les transferts SFTP et le parsing de config vivent dans des `actor` ou des fonctions `async`
  isolées. Ne pas contourner un avertissement de concurrence par `@unchecked Sendable` ou
  `nonisolated(unsafe)` — corriger le découpage.
- **Erreurs** : `throws` avec des erreurs typées et un message présentable à l'utilisateur. Pas de
  `try!`, pas de `fatalError` sur un chemin atteignable, pas de force unwrap hors tests.
- **Persistance** : tout modèle sérialisé porte un `schemaVersion` et a un test de migration.
- **Nommage** : identifiants et API en anglais (convention Swift) ; commentaires, documentation et
  messages d'interface en français.
- **Commentaires** : expliquer le *pourquoi* d'un choix non évident, pas le *quoi* du code.
- **Tests** : obligatoires pour les quatre types purs cités plus haut. Pas de tests d'UI.

## Pièges connus

- **Le SFTP a besoin d'une session terminal ouverte vers l'hôte.** Il se greffe sur le socket de
  multiplexage ; sans maître vivant, il répond « aucune session ouverte » et n'ouvre **jamais** de
  connexion neuve — ça rejouerait la 2FA ou ferait clignoter une clé FIDO.
- **OSC 7** est la base du cwd distant (drag & drop, restauration à la reconnexion). Si SwiftTerm
  n'expose pas les OSC arbitraires, observer le flux PTY *en amont* du terminal plutôt que forker.
- **Onglets natifs sous SwiftUI** : support partiel, prévoir `NSWindow.tabbingMode` /
  `tabbingIdentifier` via AppKit.
- **Rendu SwiftTerm en CoreText** : mesurer avec 8 panes actifs avant d'empiler les fonctionnalités.
- **Groupes de menus SwiftUI** : `CommandGroup(after: .saveItem)` ne produit rien ici — Termix n'est
  pas une app à documents, ce groupe est vide et son contenu est jeté sans avertissement. Une entrée
  de menu se vérifie sur l'app lancée (l'API d'accessibilité suffit), pas au compilateur.
- **Surcharger SwiftTerm** : `keyDown` et `becomeFirstResponder` sont `public override`, donc
  inaccessibles hors module. Pour la saisie, le point d'entrée est
  `LocalProcessTerminalView.send(source:data:)`, qui est `open`.
