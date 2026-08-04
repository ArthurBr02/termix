# Termix

App macOS native (Swift/SwiftUI) : plusieurs terminaux dans une grille malléable, gestion d'hôtes
SSH adossée à `~/.ssh/config`, et navigateur SFTP avec édition distante.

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
- Dépendances SPM, volontairement limitées à deux :
  - [SwiftTerm](https://github.com/migueldeicaza/SwiftTerm) — émulateur VT (`TerminalView`, `LocalProcessTerminalView`)
  - [Citadel](https://github.com/orlandos-nl/Citadel) — SSH/SFTP (utilisé **uniquement** pour SFTP)
- Les sessions terminal SSH passent par `/usr/bin/ssh`, jamais par Citadel.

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
  Terminal/    TerminalPaneView, LocalSession, SSHSession, SessionManager,
               OSC7Parser, InputBroadcaster, DangerGuard
  SSH/         SSHConfigParser, SSHConfigWriter, HostStore
  SFTP/        SFTPService, FileBrowserView, TransferQueue, RemoteEditSession
  UI/          SidebarView, CommandPalette, HostEditor, WorkspaceEditor, Preferences
  Support/     JSONStore, Keychain, AppLogger
Tests/
```

`GridEngine`, `SSHConfigParser`, `OSC7Parser` et `DangerGuard` sont des **types purs, sans import
SwiftUI ni AppKit**. C'est ce qui les rend testables unitairement — ne pas y faire fuiter d'UI.

## Règles non négociables

1. **`~/.ssh/config` de l'utilisateur n'est jamais réécrit.** Termix écrit exclusivement dans
   `~/.ssh/config.d/termix.conf`, et n'ajoute au plus qu'une ligne `Include` en tête du fichier
   principal, après copie horodatée. Aucune réécriture globale, aucune reformulation, aucun tri.
2. **Aucun secret hors Keychain.** Passphrases et mots de passe ne transitent pas par les JSON, les
   logs, ni les messages d'erreur.
3. **Pas d'entitlement `app-sandbox`.** La distribution est Developer ID ; le sandbox casserait
   l'accès à `~/.ssh` et à `ssh-agent`.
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

- **Citadel ne gère pas l'authentification par ssh-agent** et son support RSA passe par un fork de
  NIOSSH. Une clé RSA, en agent ou sur YubiKey fera échouer le SFTP alors que le terminal fonctionne.
  Replis prévus dans `PLAN_INITIAL.md` (J3).
- **OSC 7** est la base du cwd distant (drag & drop, restauration à la reconnexion). Si SwiftTerm
  n'expose pas les OSC arbitraires, observer le flux PTY *en amont* du terminal plutôt que forker.
- **Onglets natifs sous SwiftUI** : support partiel, prévoir `NSWindow.tabbingMode` /
  `tabbingIdentifier` via AppKit.
- **Rendu SwiftTerm en CoreText** : mesurer avec 8 panes actifs avant d'empiler les fonctionnalités.
