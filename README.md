# Termix

Application macOS native pour administrer plusieurs serveurs en parallèle : des terminaux dans une
grille malléable et enregistrable, une gestion d'hôtes SSH autonome, et un navigateur SFTP avec
édition distante.

L'objectif tient en une phrase : **ouvrir un workspace enregistré doit remettre en place, en un
clic, la grille et les sessions** — sans repayer à chaque fois le coût d'ouvrir N terminaux, de se
reconnecter à N machines et de se replacer dans les bons répertoires.

> État : **jalons J0 à J2 terminés**. Parties 1 et 2 de l'idée livrées : grille de terminaux
> malléable et enregistrable, serveurs SSH gérés par Termix, workspaces qui rouvrent la grille *et*
> les sessions, reconnexion automatique. Le SFTP arrive en J3.

---

## Démarrage rapide

```sh
# Une fois par machine : SwiftTerm embarque un shader Metal, absent d'Xcode par défaut.
xcodebuild -downloadComponent MetalToolchain

# Compiler, remplacer l'instance ouverte, lancer.
./scripts/run.sh
```

### Prérequis

| | |
|---|---|
| macOS | 26 ou plus récent |
| Xcode | 26.6 ou plus récent (Swift 6.3) |
| Metal Toolchain | `xcodebuild -downloadComponent MetalToolchain` |

Aucune installation de dépendances : SwiftTerm et Citadel sont résolus par SPM à la compilation.

---

## Commandes

### `scripts/run.sh` — compiler et lancer

```sh
./scripts/run.sh                 # compile en Debug et lance
./scripts/run.sh --release       # compile en Release
./scripts/run.sh --logs          # lance puis suit le journal de l'app
./scripts/run.sh --build-only    # compile sans lancer
./scripts/run.sh --clean         # vide le dossier de build d'abord
```

Le script remplace l'instance déjà ouverte : sans ça, `open` se contenterait de ramener l'ancienne
version au premier plan. Il ne montre que les erreurs et les avertissements, et ressort le chemin du
journal complet si la compilation échoue.

### Compilation et tests directs

```sh
xcodebuild -scheme Termix -destination 'platform=macOS' build
xcodebuild -scheme Termix -destination 'platform=macOS' test
xcodebuild -scheme Termix -destination 'platform=macOS' test -only-testing:TermixTests/GridEngineTests
```

### `scripts/notarize.sh` — distribution

```sh
DEVELOPMENT_TEAM=XXXXXXXXXX ./scripts/notarize.sh
```

Archive en Release, signe en Developer ID, notarise et agrafe. Prérequis : un certificat
« Developer ID Application » dans le trousseau, et un profil de notarisation enregistré une fois :

```sh
xcrun notarytool store-credentials termix \
  --apple-id <identifiant> --team-id <TEAM_ID> --password <mot-de-passe-app>
```

Le projet est signé ad hoc (`CODE_SIGN_IDENTITY = "-"`) pour le développement ; le script surcharge
l'identité au moment d'archiver. Aucun secret ne transite par le script : `notarytool` va les
chercher dans le trousseau.

---

## Raccourcis

| Raccourci | Action |
|---|---|
| `Cmd+D` | Scinder le pane verticalement |
| `Cmd+Shift+D` | Scinder le pane horizontalement |
| `Cmd+W` | Fermer le pane |
| `Cmd+Entrée` | Zoomer / réduire le pane |
| `Cmd+Option+←↑→↓` | Déplacer le focus vers le pane voisin |
| `Cmd+F` | Rechercher dans le scrollback du pane |
| `Cmd+S` | Enregistrer la disposition courante |
| `Cmd+Maj+S` | Enregistrer le workspace (grille + sessions) |
| `Cmd+N` | Nouvel onglet |

`Cmd+W` ferme un pane et non la fenêtre — convention iTerm2, assumée.

Une cellule dont la fermeture ne peut être absorbée par aucun voisin reste en place et affiche un
lanceur, plutôt que de casser la grille.

---

## Architecture

```
Termix/
  App/         TermixApp, AppState, WindowController, Commands
  Grid/        GridEngine, GridGeometry, GridLayout, GridView,
               GridDividerView, LayoutStore, LayoutThumbnail
  Terminal/    TerminalPaneView, TerminalSession, SessionManager,
               TermixTerminalView, ProcessDirectory, OSC7Parser
  SSH/         TermixHost, SSHCommandBuilder, ShellIntegration, HostStore
  SFTP/        (J3)
  UI/          RootView, SidebarView, HostEditor, ShellIntegrationSheet
  Support/     JSONStore, AppLogger
TermixTests/   GridEngineTests, GridGeometryTests, OSC7ParserTests, JSONStoreTests,
               SSHCommandBuilderTests, ShellIntegrationTests, WorkspaceTests
```

Le projet utilise les **groupes synchronisés** d'Xcode 16+ : tout fichier déposé dans `Termix/` ou
`TermixTests/` entre automatiquement dans sa cible, sans toucher au `.xcodeproj`.

### Choix structurants

**La grille suit le modèle de CSS Grid.** `columns` et `rows` sont des fractions sommant à 1, et
chaque cellule occupe une plage de pistes `(col, row, colSpan, rowSpan)`. Rien n'est exprimé en
points : une disposition doit survivre à un changement d'écran.

**`GridEngine` est un type pur**, sans `import SwiftUI` ni `AppKit`. C'est ce qui permet d'éprouver
ses invariants — aucun recouvrement, couverture totale, fractions sommant à 1, aucune frontière de
piste inutilisée — sur des séquences d'opérations aléatoires plutôt que de constater les bugs à
l'écran. Même règle pour `OSC7Parser`, `SSHCommandBuilder`, et plus tard `DangerGuard`.

**La `NSView` de SwiftTerm appartient à la session, pas à la vue SwiftUI.** SwiftUI reconstruit son
arbre à chaque mutation d'état ; créer le terminal dans `makeNSView` tuerait le shell à chaque
affichage.

**Le répertoire courant local est lu dans le noyau** (`proc_pidinfo`), pas via OSC 7. macOS ne
charge son intégration shell que depuis `/etc/zshrc_$TERM_PROGRAM`, donc uniquement sous
Terminal.app ; lire le noyau est exact, marche avec n'importe quel shell, et évite de mentir sur
`TERM_PROGRAM`. L'OSC 7 reste indispensable pour les hôtes distants, où le noyau local ne peut rien
dire — d'où `OSC7Parser`, déjà écrit et testé.

**Les hôtes de Termix n'ont rien à voir avec `~/.ssh/config`.** Ce fichier n'est ni lu ni écrit :
les deux concepts sont dissociés. Une fiche d'hôte porte tout ce qu'il faut pour se connecter, et
Termix passe ces options en clair sur la ligne de commande de `ssh`. Contrepartie assumée : un hôte
créé dans Termix n'existe qu'ici, `ssh mon-hôte` depuis un autre terminal ne le connaît pas.

**Les sessions terminal SSH passent par `/usr/bin/ssh`**, jamais par Citadel : ssh-agent, FIDO et la
2FA fonctionnent dès le premier jour, et tes réglages globaux de `ssh_config` continuent de
s'appliquer comme pour n'importe quel `ssh`. Citadel ne sert qu'au SFTP.

**Un workspace embarque sa grille au lieu de la référencer.** Un workspace dont la disposition
aurait été supprimée serait irréparable : ses affectations pointent sur des cellules qui
n'existeraient plus. Un pane dont le *serveur* a disparu, lui, s'ouvre en « hôte introuvable » avec
un bouton de réassignation — ni crash, ni repli silencieux sur un shell local.

**`SSHCommandBuilder` est un type pur, et c'est là que se joue la sûreté.** Termix n'utilise aucun
shell, donc pas d'injection de commande possible ; le risque réel est l'injection *d'argument* —
une valeur commençant par `-` que `ssh` relirait comme une option. D'où la validation stricte de
l'adresse et de l'utilisateur, et le `--` avant la destination.

### Règles non négociables

1. **`~/.ssh/config` n'est ni lu ni écrit.** Les hôtes de Termix sont un concept séparé.
2. **Aucun secret hors Keychain.** Ni dans les JSON, ni dans les logs, ni dans les messages
   d'erreur.
3. **Pas d'entitlement `app-sandbox`.** Le sandbox casserait l'accès aux clés SSH, au socket
   ssh-agent et au `fork/exec` du PTY. La distribution passe donc par Developer ID, jamais par le
   Mac App Store.
4. **Les invariants de grille sont vérifiés après chaque mutation** dans les tests.

---

## Données

Tout est rangé dans `~/Library/Application Support/Termix/`, en JSON lisible et versionné.

| Fichier | Contenu |
|---|---|
| `layouts.json` | Dispositions enregistrées |
| `hosts.json` | Serveurs : adresse, utilisateur, port, clé, rebond, options, tag production |
| `workspaces.json` | Grille + contenu de chaque cellule, pour tout rouvrir d'un clic |

Chaque document porte un `schemaVersion`. Un fichier écrit par une version plus récente de Termix
est **refusé et laissé intact** plutôt que réécrit par-dessus, et un fichier illisible n'empêche pas
l'app de servir de terminal.

---

## Feuille de route

| Jalon | Contenu | État |
|---|---|---|
| **J0** | Projet, dépendances, signature, spikes OSC 7 et onglets natifs | ✅ |
| **J1** | Grille, terminaux locaux, dispositions enregistrées | ✅ |
| **J2** | Hôtes, sessions SSH, reconnexion, workspaces | ✅ |
| **J3** | SFTP, transferts, drag & drop, édition distante | ⏳ |
| **J4** | Broadcast d'entrée, garde-fou production, palette de commandes, snippets | ⏳ |

Reporté après la v1 : option « coucher sous tmux » par hôte, tmux control-mode, sync iCloud,
monitoring d'hôte, journalisation de session, FTPS.

Les décisions d'architecture et le journal des écarts vivent dans `specs/PLAN_INITIAL.md` et
`specs/progress.md` (non versionnés). L'écart le plus important à ce jour : les hôtes devaient
initialement s'adosser à `~/.ssh/config` ; ils en sont désormais totalement dissociés.

---

## Dépendances

| | | |
|---|---|---|
| [SwiftTerm](https://github.com/migueldeicaza/SwiftTerm) | 1.15.0 | Émulateur VT, PTY local |
| [Citadel](https://github.com/orlandos-nl/Citadel) | 0.12.1 | SFTP *(J3)* |

Volontairement limitées à deux. Toute dépendance supplémentaire doit être justifiée dans
`specs/progress.md`.
