# Termix Linux — plan de port C++/Qt6

## Contexte

Termix existe en Swift/SwiftUI pour macOS 26+ : 78 fichiers, ~14 200 lignes dont ~2 800 de tests,
jalons J0 à J5 écrits. L'objectif est d'en produire une **copie à parité fonctionnelle et à parité
de formats** pour Linux, en C++, sans figer la version macOS qui reste la version principale.

Le port est réaliste parce que la décision structurante a déjà été prise côté macOS : **tout ce qui
touche SSH passe par `/usr/bin/ssh`**, terminal comme SFTP, via le multiplexage `ControlMaster`.
Cette moitié du logiciel — `SSHCommandBuilder`, `ControlChannel`, `ControlSocket`, `SFTPWire`,
`SFTPService`, `CronService` — n'appelle aucune API système propriétaire : elle se transpose
littéralement. La seule vraie inconnue est le remplacement de **SwiftTerm**, qui n'a pas
d'équivalent Linux offrant à la fois l'interception des frappes avant le PTY (indispensable à
`InputBroadcaster` et `DangerGuard`) et l'accès aux OSC arbitraires (indispensable à l'OSC 7).

Résultat attendu : `linux/` produit un binaire `termix` qui, lancé sur le `~/.config/termix` copié
depuis un Mac, retrouve les mêmes hôtes, les mêmes dispositions et les mêmes workspaces.

## Décisions arrêtées

| Sujet | Décision |
|---|---|
| Niveau de parité | Fonctionnelle **et** de formats : mêmes JSON, mêmes `schemaVersion`, même comportement observable. L'UI suit les conventions Linux. |
| Pile | **Qt6 (QtWidgets) + libvterm**, rendu terminal maison en `QPainter` |
| Norme / build | **C++20**, CMake, Qt6 pris dans la distribution, libvterm vendored (`third_party/`) |
| Concurrence | **Boucle d'événements Qt seule** : `QProcess` ↔ `Process`, `QSocketNotifier` ↔ `DispatchIO`, signaux/slots ↔ continuations. Aucun second runtime, aucun thread worker. |
| Dépôt | Monorepo : `macos/`, `linux/`, `specs/` partagé à la racine |
| Tests | Port **cas par cas** en **Catch2 v3** — c'est le contrat de parité |
| Dates JSON | **ISO-8601 des deux côtés**, `schemaVersion` incrémenté, décodage tolérant à l'ancien `Double` |
| Catégories d'hôtes | `category` **chaîne libre et facultative** sur la fiche, aucune entité : la liste se déduit des hôtes. `hosts.json` en **schéma 3**. Groupes alphabétiques, repli persisté sous `hosts:<nom>` dans `collapsedSidebarSections` |
| Échange de configuration | Un `ConfigArchive` **partagé** : les six documents dans un JSON, chacun gardant **son propre** `schemaVersion`, sections facultatives, refus global sur schéma trop récent. Import en Fusionner (par identifiant) ou Remplacer |
| Onglets | `QTabBar` dans la fenêtre (un onglet par workspace) |
| Emplacement | Tout dans `$XDG_CONFIG_HOME/termix` (défaut `~/.config/termix`) |
| Raccourcis | `⌘X` → `Ctrl+Maj+X`, **sans exception** |
| Réveil | QtDBus → `org.freedesktop.login1.Manager.PrepareForSleep`, repli silencieux |
| Police / thème | Bloc `terminal` **optionnel** dans `preferences.json`, ignoré par macOS |
| Distribution | Hors périmètre : `cmake --install` suffit |
| CI | GitHub Actions, job Linux d'abord (compilation + Catch2), job macOS ensuite |

### Pourquoi Qt6 + libvterm plutôt qu'un widget tout fait

- **QTermWidget** (dérivé de Konsole) aurait fait gagner des semaines, mais il est en **GPL-2.0** :
  il contaminerait la licence de l'app. Et l'interception fine des frappes comme l'accès aux OSC
  arbitraires y passeraient par des event filters et du patch.
- **VTE** (GNOME Terminal) est LGPL-2.1 donc utilisable en lien dynamique, mais impose sa boîte :
  intercepter avant l'envoi au PTY et lire les OSC arbitraires y est bridé, et gtkmm est moins
  agréable que Qt en C++.
- **libvterm** est MIT, ne fait que l'automate VT, et laisse le contrôle total : c'est exactement ce
  dont `InputBroadcaster`, `DangerGuard` et `OSC7Parser` ont besoin. Le prix est d'écrire le rendu,
  le scrollback, la sélection et la recherche.

## Étape 0 — Réorganisation du dépôt ✅ *(commit `25200b4`)*

`Termix/`, `TermixTests/`, `Termix.xcodeproj/`, `Config/` et `scripts/` déplacés dans `macos/`.
Aucun contenu modifié : `project.pbxproj` n'a que des chemins relatifs au `.xcodeproj`, et les
scripts calculent leur racine depuis leur propre emplacement.

Puis : `CLAUDE.md` racine réduit au commun, `macos/CLAUDE.md` et `linux/CLAUDE.md` créés, ce plan et
`progress-linux.md` ajoutés à `specs/`, README et `.gitignore` mis à jour.

## Étape 0 bis — Migration ISO-8601 côté macOS

Prérequis à la parité des formats, à faire **avant** d'écrire le premier lecteur JSON C++.

`JSONStore.save` (`macos/Termix/Support/JSONStore.swift`) n'installe aucune `dateEncodingStrategy` :
les `Date` partent en `Double` = secondes depuis le 1ᵉʳ janvier **2001** UTC, l'époque de référence
d'Apple. Trois champs sont concernés : `TermixHost.lastConnected`, `Workspace.lastOpened`,
`CronHistoryEntry.savedAt`.

- `encoder.dateEncodingStrategy = .iso8601`, et `decoder.dateDecodingStrategy` sur une stratégie
  **personnalisée** acceptant les deux formes : chaîne ISO-8601, ou nombre interprété comme
  `Date(timeIntervalSinceReferenceDate:)`.
- Incrémenter `currentSchemaVersion` de `hosts.json`, `workspaces.json`, `cron-history.json`.
- Un test de migration par document dans `macos/TermixTests/JSONStoreTests.swift`.

## Correspondance macOS → Linux

| macOS | Linux | Où |
|---|---|---|
| SwiftTerm `LocalProcessTerminalView` | libvterm + `TerminalWidget` maison | à écrire, L1 |
| PTY local (SwiftTerm) | `forkpty(3)` + `QSocketNotifier` | `terminal/Pty.cpp` |
| `Process` / `DispatchIO` | `QProcess` (canaux séparés, `readyRead`) | `support/ProcessRunner.cpp` |
| `actor` + `async/await` | objets sur la boucle Qt + signaux | partout |
| `proc_pidinfo(PROC_PIDVNODEPATHINFO)` | `readlink("/proc/<pid>/cwd")` | `terminal/ProcessDirectory.cpp` |
| `NSWorkspace.didWakeNotification` | QtDBus, `PrepareForSleep(false)` sur le bus système | `app/SleepWatcher.cpp` |
| `DispatchSource` vnode | `QFileSystemWatcher` (inotify) | `sftp/RemoteEditSession.cpp` |
| `NSPasteboard` (4 sites) | `QGuiApplication::clipboard()` | — |
| `NSWorkspace.open` | `$VISUAL` → `$EDITOR` → `xdg-open` | `sftp/RemoteEditSession.cpp` |
| `activateFileViewerSelecting` | DBus `org.freedesktop.FileManager1.ShowItems`, repli `xdg-open` | `sftp/FileBrowserWidget.cpp` |
| `NSWindow.tabbingIdentifier` | `QTabBar` dans `MainWindow` | `app/MainWindow.cpp` |
| `Application Support/Termix` | `$XDG_CONFIG_HOME/termix` | `support/Paths.cpp` |
| `JSONEncoder(.prettyPrinted, .sortedKeys)` | nlohmann/json `dump(2)` (clés triées par défaut) | `support/JsonStore.cpp` |
| `os.Logger` | `QLoggingCategory` (`termix.store`, `termix.terminal`, …) | `support/Logger.hpp` |
| `ControlSocket.maximumPathLength = 100` | 104 sur Linux (`sun_path` fait 108) | `ssh/ControlSocket.cpp` |
| SF Symbols | `QIcon::fromTheme`, repli SVG embarqués | `ui/` |
| `NSSavePanel` / `NSOpenPanel` | `QFileDialog::getSaveFileName` / `getOpenFileName` | `ui/ConfigDialogs.cpp` |
| Onglets `TabView` des Préférences | `QTabWidget` dans le dialogue de réglages | `ui/PreferencesDialog.cpp` |
| `ConfigTransfer` (`@MainActor`) | objet sur la boucle Qt, mêmes `snapshot()` / `adopt()` | `support/ConfigTransfer.cpp` |

Ce qui ne bouge pas du tout, et n'est que de la traduction de langage : `SSHCommandBuilder`,
`ControlChannel`, `SFTPWire`, `SFTPService`, `CronExpression`, `CrontabDocument`, `CronService`,
`ShellIntegration`, `GridEngine`, `GridGeometry`, `OSC7Parser`, `DangerGuard`, `TypedLine`,
`SnippetTemplate`, `FuzzyMatch`, `ConfigArchive`.

## Raccourcis clavier

Règle unique : `⌘X` → `Ctrl+Maj+X`. `Ctrl+C`, `Ctrl+D`, `Ctrl+Z`, `Ctrl+L` **partent toujours au
processus** et ne sont jamais capturés par l'application — non négociable pour un outil
d'administration. Le tableau complet, une ligne par entrée de `macos/Termix/App/Commands.swift`, se
dresse en L2 et se vérifie sur l'app lancée.

## Architecture C++

Voir `linux/CLAUDE.md` pour l'arborescence. Deux principes :

- Les noms de fichiers reprennent ceux de `macos/Termix/`, pour que la dérive se voie.
- Les types purs n'incluent **rien de Qt** : `<string>`, `<vector>`, `<optional>`, `Result<T,E>` et
  nlohmann/json. Même règle que côté Swift, et même raison.

Les `enum Error` typés de Swift deviennent des `struct` portant un `std::string message() const`,
retournés dans un `Result<T, E>` maison (`std::expected` n'est pas disponible en C++20). Pas
d'exceptions dans les types purs.

## Jalons

### L0 — Socle et types purs *(aucune UI, tout vérifiable)*

- Étapes 0 et 0 bis.
- `CMakeLists.txt`, presets, Catch2 v3 et nlohmann/json par `FetchContent`, libvterm vendored,
  `compile_commands.json`.
- CI GitHub Actions : Ubuntu, `cmake --build` + `ctest`, à chaque commit.
- Port des types purs et de **toutes** leurs suites de tests, cas par cas :
  `GridEngineTests` (428 l.), `SSHCommandBuilderTests` (379 l.), `CrontabDocumentTests` (312 l.),
  `CronExpressionTests` (264 l.), `SFTPWireTests` (209 l.), `DangerGuardTests` (153 l.),
  `SnippetTemplateTests` (138 l.), `GridGeometryTests` (126 l.), `OSC7ParserTests` (123 l.),
  `TypedLineTests` (110 l.), plus `FuzzyMatch`.
- `support/` : `Paths` (XDG), `JsonStore` + tests de migration, `ProcessRunner`, `Logger`.
- Les modèles `Codable` deviennent des structs avec `to_json`/`from_json` nlohmann.
- **Dette de schéma à solder en priorité** : `TermixHost.category` (facultative) et
  `HostsDocument::currentSchemaVersion = 3`. macOS écrit déjà du schéma 3 ; tant que le C++ reste en
  2, un dossier venu d'un Mac est refusé. Tests jumeaux à porter : le format v2 figé reste lisible,
  un v2 relu se réenregistre en v3, la catégorie fait l'aller-retour, le champ absent reste **omis**
  et jamais `null`.
- `ConfigArchive` (type pur au sens de la règle 6 : ni Qt, ni UI) — encode, décode, fusionne,
  résume. Le refus sur schéma trop récent porte sur l'archive **et** sur chacune de ses sections, et
  échoue avant toute écriture. Suite jumelle de `ConfigArchiveTests` (14 cas).

**Sortie** : `ctest` vert, aucune fenêtre.
**Recette** : la suite C++ et la suite Swift couvrent les mêmes entrées pour chaque type pur.

### L1 — Terminal *(le seul vrai risque, purgé tôt)*

- `Pty` : `forkpty` + `$SHELL`, `TIOCSWINSZ` au redimensionnement, `QSocketNotifier` en lecture.
- `VTermBridge` : `vterm_new`, callbacks `damage`/`moverect`/`movecursor`/`settermprop`/`bell`,
  **`VTermStateFallbacks` pour capter les OSC arbitraires** — c'est là qu'`Osc7Parser` se branche,
  et les OSC 0/2 pour le titre.
- `TerminalWidget` : `QPainter`, repeint sur damage rects, runs de cellules à attributs identiques
  dessinés d'un coup, cache de glyphes. Palette xterm-256 + 16 couleurs configurables.
- `Scrollback` : tampon d'historique, molette, `QScrollBar`, sélection à la souris, copie.
- **Point d'interception unique des frappes**, équivalent de `TermixTerminalView.send(source:data:)` :
  un hook `bool onUserInput(bytes)` qui, en renvoyant `false`, retient la frappe ; `forward()`
  court-circuite le hook. `InputBroadcaster` et `DangerGuard` en dépendent — à poser dès L1, même si
  rien ne l'utilise encore.
- `TerminalSession` : détient le widget (la vue appartient à la session, pas à l'UI, comme en
  Swift), état `idle/running/exited`, `reportedTitle`, `reportedDirectory`.

**Sortie** : une fenêtre, un pane, un shell local.
**Recette** : `vim`, `htop`, `less`, `tmux`, resize, couleurs 256, souris, sélection/copie ; puis
**8 panes en sortie continue**, mesure de la charge CPU comme en J1 côté macOS.

### L2 — Grille, persistance, workspaces

`GridWidget` + `GridDivider` (séparateurs déplaçables, focus clavier), zoom pane, `LayoutStore`,
`WorkspaceStore`, `SidebarWidget` (recherche, sections repliables, sélection franche — niveau du
commit `5829171`), `LayoutThumbnail` dessinée, `QTabBar` par workspace, reprise du dernier workspace
au lancement, panes orphelins. Table des raccourcis dressée et vérifiée.

Le `SidebarWidget` prévoit **dès sa conception** le second niveau des catégories d'hôtes : groupes
repliables sous la section « Hôtes », état de repli persisté dans `collapsedSidebarSections` sous
`hosts:<nom>`, et **rendu strictement plat tant qu'aucun hôte n'a de catégorie** — un utilisateur
qui ne range pas ses machines ne doit hériter ni d'un sous-en-tête ni d'une indentation. Une
recherche en cours déplie tout, groupes compris.

**Recette** : celle de J1 — grille 2×2 → fusion en colonne pleine hauteur → séparateurs →
enregistrement → relance → vignette et restauration exactes.

### L3 — Hôtes SSH et canal de contrôle

`HostStore` (`hosts.json`), éditeur de fiche, `SshCommandBuilder` branché, `ControlSocket`
(`~/.termix/cm/`, `0700` vérifié à chaque usage), `ControlChannel`, `ProcessDirectory` `/proc`,
détection de sortie + backoff + `cd` vers le dernier cwd connu, `SleepWatcher` logind, feuille
d'intégration shell, marquage production (bordure et en-tête rouges).

Côté catégories : `HostStore::categories()` (dérivée, dédupliquée, triée), `hostsIn()`,
`setCategory()`, `renameCategory()`, `clearCategory()`, avec **normalisation de la saisie à l'entrée
du magasin** — une catégorie faite d'espaces ne doit jamais exister. Champ « Catégorie » dans
l'éditeur de fiche (avec `QCompleter` sur les catégories connues), sous-menu « Catégorie » du menu
contextuel, page « Catégories » du dialogue de réglages (renommer, dissoudre — aucune fiche
supprimée), et groupement par catégorie des menus « Se connecter à… » et « Réassigner à… ».

**Recette** : hôte créé, session ouverte, socket présent en `0700`, `kill -9` du ssh → message dans
le scrollback et reconnexion ; suspension puis réveil → reconnexion immédiate. Deux hôtes rangés
dans « Acme », un laissé libre : groupes corrects, repli qui survit à un redémarrage, puis toutes
les catégories vidées → la liste redevient plate.

### L4 — SFTP, transferts, édition distante

`SftpTransport` (`QProcess` sur `ssh -s <hôte> sftp`, flux réassemblé dans un tampon — l'ordre des
octets est aussi critique qu'en Swift), `SftpService`, `FileBrowserWidget` deux volets,
`TransferQueue`, drag & drop depuis le gestionnaire de fichiers (`text/uri-list`) vers le volet
distant **et** vers un pane SSH avec repli sur la boîte de destination, `RemoteEditSession`
(`QFileSystemWatcher`, `$VISUAL`/`$EDITOR`/`xdg-open`, conflit mtime + taille à trois issues).

**Recette** : celle de J3, non encore jouée côté macOS — l'occasion de la jouer des deux côtés.

### L5 — Fonctions de confort

Snippets + `SnippetStore` + éditeur, palette de commandes (`FuzzyMatch`), `InputBroadcaster`
(bandeau orange, sortie sur Échap), `DangerGuard` branché sur le hook de L1 + panneau de réglages,
confirmations production, `PaneNotices`/toasts, **recherche dans le scrollback** avec surlignage,
tâches planifiées (`SchedulerWidget`, `EntryEditor`, `CronService`, `CronHistoryStore`).

**Recette** : celles de J4 et J5.

### L6 — Échange de configuration

`ConfigArchive` est déjà porté et testé depuis L0 ; il ne reste ici que ce qui touche à l'interface
et aux magasins. `snapshot()` / `adopt()` sur les six magasins, `ConfigTransfer` qui charge tout
avant de photographier — `CronHistoryStore` n'est lu que par la fenêtre du planificateur, et un
export lancé sans l'avoir ouverte partirait avec un historique vide. Entrées « Exporter la
configuration… » et « Importer une configuration… » dans le menu Fichier **et** dans une page
« Données » du dialogue de réglages, qui affiche aussi le chemin de `$XDG_CONFIG_HOME/termix` et
propose de l'ouvrir dans le gestionnaire de fichiers. `QFileDialog` pour les deux panneaux.

Dialogue de résumé avant application : sélecteur Fusionner / Remplacer, comptes par document
(ajouts, mises à jour, et retraits en remplacement), et en mode Remplacer le nombre de panes ouverts
qui perdront leur fiche d'hôte. **Rien ne s'écrit avant validation**, et un pane dont l'hôte
disparaît devient orphelin par le mécanisme de L2 : sa session `ssh` continue de tourner et reste
réassignable. Un schéma trop récent fait échouer l'import en entier, avec un message présentable.

**Sortie** : une configuration transportable d'une machine à l'autre, et d'une plateforme à l'autre,
en un fichier.
**Recette** : exporter depuis macOS, importer sur Linux en Fusionner puis en Remplacer, réexporter,
réimporter sur le Mac — hôtes, catégories, snippets, dispositions et workspaces identiques dans les
deux sens. Puis importer une archive dont on a mis le `schemaVersion` à 99 : message d'erreur, et
les fichiers du dossier inchangés sur le disque.

## Vérification de la parité

À jouer en fin de chaque jalon :

1. **Aller-retour du dossier de données.** Copier `~/Library/Application Support/Termix/` d'un Mac
   vers `~/.config/termix/` sur la machine Linux : hôtes, dispositions et workspaces apparaissent à
   l'identique. Puis le retour, après modification côté Linux, sans que macOS ne signale un schéma
   inconnu. **Ce test échoue tant que la dette de schéma de L0 n'est pas soldée** : macOS écrit du
   `hosts.json` en version 3, que le C++ refuse encore.
2. **Compte de cas de test.** Les suites Catch2 et swift-testing couvrent les mêmes entrées pour les
   types purs. Un écart signale une dérive.

## Hors périmètre

- Empaquetage (AppImage, Flatpak, .deb, AUR) : se décidera quand l'app existera. Flatpak est
  d'ailleurs exclu par la règle 3 — son bac à sable casserait l'accès à ssh-agent et au PTY.
- Détachement d'onglet vers une nouvelle fenêtre.
- Rendu accéléré GPU : `QPainter` d'abord, on mesure, on avise.
- Un `core/` C++ partagé que macOS consommerait : réécrirait une app qui fonctionne.
- Panneau police/thème côté macOS : le bloc `terminal` de `preferences.json` reste optionnel et
  ignoré par la version Swift.
