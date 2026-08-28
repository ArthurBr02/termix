# Termix

Application native pour administrer plusieurs serveurs en parallèle : des terminaux dans une grille
malléable et enregistrable, une gestion d'hôtes SSH autonome, et un navigateur SFTP avec édition
distante.

L'objectif tient en une phrase : **ouvrir un workspace enregistré doit remettre en place, en un
clic, la grille et les sessions** — sans repayer à chaque fois le coût d'ouvrir N terminaux, de se
reconnecter à N machines et de se replacer dans les bons répertoires.

| Dossier | Plateforme | Stack | État |
|---|---|---|---|
| `macos/` | macOS 26+ | Swift 6 / SwiftUI / SwiftTerm | Périmètre v1 couvert en code (J0–J5) |
| `linux/` | Linux | C++20 / Qt6 / libvterm | Port en cours, jalon L0 |

macOS est la version principale ; Linux la rattrape, à parité fonctionnelle **et à parité de
formats** — le dossier de données doit pouvoir être copié d'une machine à l'autre dans les deux
sens.

---

## Démarrage rapide

### macOS

```sh
cd macos

# Une fois par machine : SwiftTerm embarque un shader Metal, absent d'Xcode par défaut.
xcodebuild -downloadComponent MetalToolchain

# Compiler, remplacer l'instance ouverte, lancer.
./scripts/run.sh
```

| Prérequis | |
|---|---|
| macOS | 26 ou plus récent |
| Xcode | 26.6 ou plus récent (Swift 6.3) |
| Metal Toolchain | `xcodebuild -downloadComponent MetalToolchain` |

Aucune installation de dépendances : SwiftTerm est résolu par SPM à la compilation.

### Linux

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev libgl1-mesa-dev
cd linux
cmake --preset debug && cmake --build --preset debug
./build/debug/src/termix
```

| Prérequis | |
|---|---|
| Compilateur | GCC 12+ ou Clang 15+ (C++20) |
| CMake | 3.24 ou plus récent |
| Qt6 | modules `Widgets` et `DBus` — `qt6-base-dev` (Debian/Ubuntu), `qt6-base` (Arch) |

libvterm est embarqué dans `linux/third_party/` ; nlohmann/json et Catch2 sont récupérés par CMake.

**`linux/README.md` détaille l'installation par distribution, le premier lancement, l'emplacement
des données et les suites de tests qui demandent un serveur.**

---

## Commandes

### macOS — `scripts/run.sh`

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

```sh
xcodebuild -scheme Termix -destination 'platform=macOS' build
xcodebuild -scheme Termix -destination 'platform=macOS' test
xcodebuild -scheme Termix -destination 'platform=macOS' test -only-testing:TermixTests/GridEngineTests
```

### macOS — `scripts/notarize.sh`, distribution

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

### Linux

```sh
cmake --preset debug && cmake --build --preset debug
./build/debug/src/termix
ctest --preset debug --output-on-failure
ctest --preset debug -R GridEngine        # une seule suite
```

Les suites qui parlent à un vrai `sftp-server` ou à un `ssh localhost` se sautent d'elles-mêmes
quand ceux-ci manquent — voir `linux/README.md`.

---

## Raccourcis

macOS emploie `Cmd`, Linux la transposition `Ctrl+Maj` — sans exception, pour que `Ctrl+C`,
`Ctrl+D`, `Ctrl+Z` et `Ctrl+L` partent toujours au processus distant.

| macOS | Linux | Action |
|---|---|---|
| `Cmd+D` | `Ctrl+Maj+D` | Scinder le pane verticalement |
| `Cmd+Maj+D` | `Ctrl+Maj+Alt+D` | Scinder le pane horizontalement |
| `Cmd+W` | `Ctrl+Maj+W` | Fermer le pane |
| `Cmd+Entrée` | `Ctrl+Maj+Entrée` | Zoomer / réduire le pane |
| `Cmd+Option+←↑→↓` | `Ctrl+Maj+←↑→↓` | Déplacer le focus vers le pane voisin |
| `Cmd+F` | `Ctrl+Maj+F` | Rechercher dans le scrollback du pane |
| `Cmd+S` | `Ctrl+Maj+S` | Enregistrer la disposition courante |
| `Cmd+Maj+S` | `Ctrl+Maj+Alt+S` | Enregistrer le workspace (grille + sessions) |
| `Cmd+N` | `Ctrl+Maj+N` | Nouvel onglet |

`Cmd+W` ferme un pane et non la fenêtre — convention iTerm2, assumée.

Une cellule dont la fermeture ne peut être absorbée par aucun voisin reste en place et affiche un
lanceur, plutôt que de casser la grille.

---

## Architecture

```
macos/Termix/
  App/         TermixApp, AppState, WindowController, Commands, Workspace, WorkspaceStore
  Grid/        GridEngine, GridGeometry, GridLayout, GridView, GridDividerView,
               LayoutStore, LayoutThumbnail
  Terminal/    TerminalPaneView, TerminalSession, SessionManager, TermixTerminalView,
               ProcessDirectory, OSC7Parser, InputBroadcaster, TypedLine, DangerGuard
  SSH/         TermixHost, SSHCommandBuilder, ShellIntegration, HostStore,
               ControlChannel, ControlSocket
  SFTP/        SFTPWire, SFTPTransport, SFTPService, FileBrowserView, TransferQueue,
               RemoteEditSession
  Snippets/    Snippet, SnippetTemplate, SnippetStore
  Cron/        CronExpression, CrontabDocument, CronService, CronHistoryStore, SchedulerView
  UI/          RootView, SidebarView, CommandPalette, HostEditor, Preferences
  Support/     JSONStore, PreferencesStore, ProcessRunner, FuzzyMatch, AppLogger

linux/src/     mêmes modules, mêmes noms de fichiers, en C++/Qt6
```

Côté macOS, le projet utilise les **groupes synchronisés** d'Xcode 16+ : tout fichier déposé dans
`Termix/` ou `TermixTests/` entre automatiquement dans sa cible, sans toucher au `.xcodeproj`.

### Choix structurants

**Tout ce qui touche à SSH passe par `/usr/bin/ssh`**, terminal comme SFTP. Les sessions ouvrent un
`ControlMaster` ; le SFTP se greffe dessus (`ssh -s hôte sftp`) et Termix parle le protocole SFTP v3
lui-même. Termix ne lit donc aucune clé privée et ne manipule aucun secret : ssh-agent, clé
matérielle, 2FA, `ProxyCommand` et rebonds fonctionnent dès le premier jour, parce que c'est `ssh`
qui s'en charge. C'est aussi ce qui rend le port Linux faisable : cette moitié du logiciel n'appelle
aucune API système propriétaire.

**La grille suit le modèle de CSS Grid.** `columns` et `rows` sont des fractions sommant à 1, et
chaque cellule occupe une plage de pistes `(col, row, colSpan, rowSpan)`. Rien n'est exprimé en
points : une disposition doit survivre à un changement d'écran.

**`GridEngine` est un type pur**, sans dépendance d'interface. C'est ce qui permet d'éprouver ses
invariants — aucun recouvrement, couverture totale, fractions sommant à 1, aucune frontière de piste
inutilisée — sur des séquences d'opérations aléatoires plutôt que de constater les bugs à l'écran.
Même règle pour `OSC7Parser`, `SSHCommandBuilder`, `SFTPWire`, `DangerGuard`, `TypedLine`,
`CronExpression` et `CrontabDocument`. Les deux implémentations portent les mêmes tests sur ces
types : c'est le contrat de parité.

**La vue du terminal appartient à la session, pas à l'interface.** SwiftUI reconstruit son arbre à
chaque mutation d'état ; créer le terminal dans `makeNSView` tuerait le shell à chaque affichage.

**Le répertoire courant local est lu dans le noyau** — `proc_pidinfo` sur macOS,
`/proc/<pid>/cwd` sur Linux — et non via OSC 7. C'est exact, immédiat, et indépendant du shell.
L'OSC 7 reste indispensable pour les hôtes distants, où le noyau local ne peut rien dire.

**Les hôtes de Termix n'ont rien à voir avec `~/.ssh/config`.** Ce fichier n'est ni lu ni écrit :
les deux concepts sont dissociés. Une fiche d'hôte porte tout ce qu'il faut pour se connecter, et
Termix passe ces options en clair sur la ligne de commande de `ssh`. Contrepartie assumée : un hôte
créé dans Termix n'existe qu'ici, `ssh mon-hôte` depuis un autre terminal ne le connaît pas.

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
2. **Termix ne manipule aucun secret** — ni passphrase, ni mot de passe, ni clé privée. Rien dans
   les JSON, les logs ou les messages d'erreur.
3. **Pas de bac à sable.** Ni entitlement `app-sandbox` sur macOS, ni Flatpak sur Linux : l'accès
   aux clés SSH, au socket ssh-agent et au `fork/exec` du PTY en dépend. La distribution macOS passe
   donc par Developer ID, jamais par le Mac App Store.
4. **Les invariants de grille sont vérifiés après chaque mutation** dans les tests.
5. **Les deux implémentations lisent et écrivent les mêmes fichiers**, et leurs suites de tests
   couvrent les mêmes cas pour les types purs.

---

## Données

Un dossier unique, en JSON lisible et versionné.

| Plateforme | Dossier |
|---|---|
| macOS | `~/Library/Application Support/Termix/` |
| Linux | `$XDG_CONFIG_HOME/termix/` (défaut `~/.config/termix/`) |

| Fichier | Contenu |
|---|---|
| `layouts.json` | Dispositions enregistrées |
| `hosts.json` | Serveurs : adresse, utilisateur, port, clé, rebond, options, tag production |
| `workspaces.json` | Grille + contenu de chaque cellule, pour tout rouvrir d'un clic |
| `snippets.json` | Commandes réutilisables et leurs paramètres |
| `preferences.json` | Motifs de commandes dangereuses, état de la barre latérale |
| `cron-history.json` | Sauvegardes des crontabs avant modification |

Chaque document porte un `schemaVersion`. Un fichier écrit par une version plus récente de Termix
est **refusé et laissé intact** plutôt que réécrit par-dessus, et un fichier illisible n'empêche pas
l'app de servir de terminal. Les dates sont en ISO-8601 pour que le dossier voyage entre
plateformes.

---

## Feuille de route

### macOS

| Jalon | Contenu | État |
|---|---|---|
| **J0** | Projet, dépendances, signature, spikes OSC 7 et onglets natifs | ✅ |
| **J1** | Grille, terminaux locaux, dispositions enregistrées | ✅ |
| **J2** | Hôtes, sessions SSH, reconnexion, workspaces | ✅ |
| **J3** | SFTP, transferts, drag & drop, édition distante | écrit, recette à jouer |
| **J4** | Broadcast d'entrée, garde-fou production, palette de commandes, snippets | écrit, recette à jouer |
| **J5** | Tâches planifiées : cron par le canal de contrôle | écrit, recette à jouer |

### Linux

| Jalon | Contenu | État |
|---|---|---|
| **L0** | CMake, Catch2, CI, types purs et leurs tests | ⏳ |
| **L1** | PTY, libvterm, widget terminal, scrollback, sélection | ⏳ |
| **L2** | Grille, persistance, workspaces, onglets | ⏳ |
| **L3** | Hôtes SSH, canal de contrôle, reconnexion | ⏳ |
| **L4** | SFTP, transferts, édition distante | ⏳ |
| **L5** | Snippets, diffusion, garde-fou, recherche, tâches planifiées | ⏳ |

Reporté après la v1 : option « coucher sous tmux » par hôte, tmux control-mode, sync iCloud,
monitoring d'hôte, journalisation de session, FTPS, empaquetage Linux.

Les décisions d'architecture et le journal des écarts vivent dans `specs/` (non versionné) :
`PLAN_INITIAL.md` et `progress.md` pour macOS, `PLAN_LINUX.md` et `progress-linux.md` pour le port.
L'écart le plus important à ce jour : les hôtes devaient initialement s'adosser à `~/.ssh/config` ;
ils en sont désormais totalement dissociés. Le second : Citadel, prévu pour le SFTP, a été
abandonné au profit du sous-système `sftp` ouvert sur le canal de contrôle.

---

## Dépendances

| macOS | | |
|---|---|---|
| [SwiftTerm](https://github.com/migueldeicaza/SwiftTerm) | 1.15.0 | Émulateur VT, PTY local |

| Linux | | |
|---|---|---|
| Qt6 (Widgets, DBus) | ≥ 6.4 | Interface, processus, DBus |
| [libvterm](https://www.leonerd.org.uk/code/libvterm/) | vendored | Automate VT (le rendu est à nous) |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.11+ | Persistance |
| [Catch2](https://github.com/catchorg/Catch2) | v3 | Tests |

Volontairement limitées. Toute dépendance supplémentaire doit être justifiée dans le `progress` de
la plateforme.
