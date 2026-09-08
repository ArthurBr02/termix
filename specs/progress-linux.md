# Termix Linux — Avancement

Suivi d'exécution de `PLAN_LINUX.md`. À mettre à jour en fin de chaque tâche, pas en fin de jalon.

**Légende** : `[ ]` à faire · `[~]` en cours · `[x]` fait et vérifié · `[!]` bloqué (raison en note)

**État au 2026-08-05** — Étapes 0 et 0 bis terminées, **L0 bien avancé**. Le dépôt est réorganisé en
`macos/` + `linux/` avec `specs/` partagé, les formats JSON sont neutres (dates en ISO-8601), le
socle CMake/Catch2/CI tourne. Portés avec leurs tests : `Result`, `Osc7Parser`, `TypedLine`, `Uuid`,
`DangerGuard`, `SnippetTemplate`, `FuzzyMatch`, `ShellIntegration`, `TermixHost`,
`SSHCommandBuilder` + `ControlEndpoint`, `GridLayout`/`GridEngine`/`GridGeometry`, `Iso8601`,
`Paths`, `JsonStore`, `SFTPWire`, `CronExpression` — **239 tests au vert**, y compris les tests de
citation shell qui repassent par un vrai `/bin/sh`, le test de propriété à 40×25 opérations
aléatoires sur la grille, et les changements d'heure (Europe/Paris, printemps et automne).

**Mis à jour le 2026-08-06** — macOS a livré son J6 (catégories d'hôtes, export/import de
configuration). Deux conséquences directes, inscrites en L0 : **une dette de schéma à solder en
priorité** — `hosts.json` est passé en version 3 côté macOS et le C++ est resté en 2, donc un
dossier venu d'un Mac est aujourd'hui refusé — et un type pur de plus à porter, `ConfigArchive`.
Un jalon **L6 — Échange de configuration** a été ajouté. Reste en L0 : `CrontabDocument`, la dette
de schéma, `ConfigArchive`.

**L0 terminé le 2026-08-06.** Dette de schéma soldée (`category` + schéma 3), `CrontabDocument`
porté (25 cas, jumeaux de `CrontabDocumentTests.swift`), `ConfigArchive` porté (14 cas). Ce dernier
a tiré dans son sillage des types que le plan plaçait plus tard : `Workspace`/`PaneSpec`/
`PaneContent` (prévus en L2 avec `WorkspaceStore`), le document `PreferencesDocument` (prévu en L5
avec `PreferencesStore`) et `CronHistoryEntry`/`CronHistoryDocument` (prévus en L5 avec
`CronHistoryStore`) — `ConfigArchive` référence les six documents dans leur forme réelle, pas des
bouchons, sous peine de rejouer plus tard exactement le travail de format déjà fait ici. `Workspace`
a reçu sa suite jumelle complète (`WorkspaceTests`, 6 cas, y compris le format figé de schéma 1) ;
`PreferencesDocument` et `CronHistoryEntry` restent sans suite dédiée pour l'instant — ce sont de
simples structures de données, sans logique propre à éprouver avant l'arrivée de leur magasin.
**287 tests au vert.**

**L1 bien avancé le 2026-08-06.** `Pty`, `VTermBridge` (libvterm vendored en 0.3.3), `Scrollback`,
`TerminalWidget` (rendu, cache de glyphes, palette xterm-256, clavier, souris) et `TerminalSession`
écrits et vérifiés avec un vrai shell interactif — couleurs, glyphes Unicode, frappe, redimension-
nement, tout correct. **292 tests au vert** côté `termix_core` (dont `XtermPalette`, `ProcessDirectory`,
et `SSHTarget` porté au passage). Reste de la recette L1 (`vim`/`htop`/`tmux` en continu, 8 panes)
repoussé faute de grille pour l'exercer — voir le journal.

---

## Étape 0 — Réorganisation du dépôt

- [x] `Termix/`, `TermixTests/`, `Termix.xcodeproj/`, `Config/`, `scripts/` déplacés dans `macos/`
      (commit `25200b4`, 88 fichiers, **0 insertion 0 suppression** — déplacement pur).
      Vérifié : `xcodebuild -scheme Termix -destination 'platform=macOS' build` réussit depuis
      `macos/`. Aucun chemin absolu dans `project.pbxproj`, et les scripts calculent leur racine
      depuis leur propre emplacement.
- [x] `CLAUDE.md` racine réduit au commun ; `macos/CLAUDE.md` et `linux/CLAUDE.md` créés
- [x] `specs/PLAN_LINUX.md` et `specs/progress-linux.md`
- [x] README : section par plateforme. Deux corrections au passage, le README étant resté au niveau
      de J2 : Citadel n'est plus une dépendance, et la règle sur les secrets devient « Termix n'en
      manipule aucun ».
- [x] `.gitignore` : `linux/build/`, `compile_commands.json`

**Sortie attendue** : le dépôt accueille les deux plateformes, la version macOS compile inchangée. ✅

## Étape 0 bis — Migration ISO-8601 côté macOS

- [x] `JSONStore.makeEncoder()` / `makeDecoder()` : écriture en ISO-8601, décodage tolérant
      (chaîne ISO-8601 **ou** `Double` sur l'époque de référence d'Apple)
- [x] `currentSchemaVersion` porté à 2 pour `hosts.json`, `workspaces.json`, `cron-history.json`
- [x] Tests : écriture ISO-8601, relecture d'une date numérique de schéma 1, migration d'un
      workspace en schéma 2, refus d'une date illisible, format figé de `cron-history.json` en
      versions 1 et 2

**Sortie attendue** : les JSON de macOS sont relisibles par n'importe quelle implémentation. ✅
**Vérifié** : `xcodebuild test` → 279 tests, 21 suites, tout passe.

> Précision de la seconde : `.iso8601` n'écrit pas les fractions. Les trois champs concernés
> (`lastConnected`, `lastOpened`, `savedAt`) servent à trier et à afficher — la seconde suffit, et
> le fichier reste lisible. Si un champ date exigeait un jour mieux, il faudrait une stratégie
> `.withFractionalSeconds` **des deux côtés**.

## L0 — Socle et types purs

- [x] `CMakeLists.txt`, `CMakePresets.json`, Catch2 v3.15.3 et nlohmann/json 3.11.3 par
      `FetchContent` (archives épinglées par leur SHA-256)
- [x] CI GitHub Actions : job Ubuntu (configure, build, ctest), cache des dépendances
- [x] `support/Result` — `Result<T, E>` et sa spécialisation `Result<void, E>` (6 tests)
- [x] `Osc7Parser` et ses 20 cas
- [x] `TypedLine` et ses 12 cas
- [x] `support/Uuid` — **prérequis découvert** : `DangerRule`, `GridCell`, `TermixHost`,
      `Workspace` et `Snippet` en portent tous un. Sérialisé en majuscules (forme de
      `UUID.uuidString`), lu insensible à la casse (forme de `UUID(uuidString:)`).
- [x] `DangerGuard` et ses règles livrées, tests inclus (voir le `(?i)` dans le journal)
- [x] `SnippetTemplate` et ses tests
- [x] `FuzzyMatch` et ses tests (aucune suite Swift dédiée ; ceux de
      `SnippetTemplateTests.swift`, qui héberge aussi `FuzzyMatchTests`, portés à l'identique)
- [x] `ssh/ShellIntegration` — pas dans la liste des 11 mais requis par `SSHCommandBuilder`
      (le `cd` de reprise). Les chaînes générées (`snippet`, `installCommand`) ont été vérifiées
      octet pour octet contre la sortie réelle de Swift avant transcription (dump temporaire en
      base64 depuis un test Swift, supprimé ensuite).
- [x] `ssh/TermixHost` — struct + `to_json`/`from_json` (clé omise si absente, comme
      `encodeIfPresent` côté Swift ; `lastConnected` en `string` ISO-8601, pas de type Date propre
      encore construit)
- [x] `ssh/SSHCommandBuilder` + `ssh/ControlChannel` (seulement `ControlEndpoint`, type pur ;
      l'acteur qui ouvre le canal reste en L3) — tous les cas de `SSHCommandBuilderTests.swift`
      (hors les deux qui passent par `JSONStore`, reportés à `support/JsonStore`)
- [x] `support/Paths` (XDG, avec repli `getpwuid` si ni `XDG_CONFIG_HOME` ni `HOME`)
- [x] `support/Iso8601` — format/parse ISO-8601 seconde entière + constante de l'époque de
      référence d'Apple ; `support/JsonDate.hpp` en tire un lecteur de champ tolérant (chaîne ISO
      **ou** nombre) partagé par tous les documents qui portent une date
- [x] `support/JsonStore` — `load<T>()`/`save<T>()` génériques (sonde de schéma avant décodage
      complet, écriture atomique par fichier temporaire + renommage), `LayoutsDocument` ajouté à
      `GridLayout` pour servir de document de test. Les deux tests reportés de
      `SSHCommandBuilderTests.swift` (aller-retour JSON, format `hosts.json` v1) sont maintenant
      portés aussi.
- [x] `GridLayout` (types + erreurs), `GridEngine` (validate/split/close/resize/canonicalized),
      `GridGeometry` (dividers/neighbour) — tous les cas de `GridEngineTests.swift` et
      `GridGeometryTests.swift`, propriété aléatoire comprise (même graine SplitMix64, 40×25)
- [x] `SFTPWire` — trames, requêtes, décodage des six réponses, attributs (aller-retour et
      attributs étendus sautés sans désynchroniser la lecture) ; tous les cas de
      `SFTPWireTests.swift`. `Response` est un `std::variant` à six alternatives plutôt qu'un
      enum à cas associés — `Result<Response::Any, WireError>` en tient lieu pour le `throws`.
- [x] `CronExpression` — analyse, description en français, `next()` avec vrais changements
      d'heure (Europe/Paris). Pas de `Calendar`/`TimeZone` : `TZ` basculé le temps du calcul
      (`setenv`/`tzset`) puis `mktime`/`localtime_r`, qui lisent la même base IANA que Foundation
      — aucune dépendance nouvelle. Tous les cas de `CronExpressionTests.swift`.
- [x] `CrontabDocument` — analyse par plages d'octets, jamais reformaté ; dialectes `user`/`system`,
      `%` échappé ou non, patch/suppression/ajout chirurgicaux, condensé SHA-256. Tous les cas de
      `CrontabDocumentTests.swift` (25). SHA-256 écrit à la main (`support/Sha256`) plutôt que
      d'ajouter une dépendance OpenSSL/libcrypto pour ce seul usage — voir le journal.
- [x] **Dette de schéma soldée** : `TermixHost::category` (facultative) et
      `HostsDocument::currentSchemaVersion = 3`. Tests jumeaux portés depuis `JSONStoreTests.swift` :
      le format v2 figé reste lisible (`category` absente), un v2 relu se réenregistre en v3, la
      catégorie fait l'aller-retour, et le champ absent reste **omis**, jamais `null`.
- [x] `support/ConfigArchive` — six documents dans un JSON, chacun avec son propre `schemaVersion`,
      sections facultatives, fusion par identifiant, résumé. Refus global (archive **et** sections)
      sur schéma trop récent, avant toute écriture. Suite jumelle de `ConfigArchiveTests.swift`
      (14 cas). Type pur au sens de la règle 6 : ni Qt, ni UI. `decoded(from:)` devient la fonction
      libre `decodeConfigArchive` — un `Result<ConfigArchive, ArchiveError>` stocke un `ConfigArchive`
      par valeur, ce que la méthode statique ne peut pas faire depuis l'intérieur de sa propre
      définition (type incomplet). A tiré dans son sillage, en avance sur le plan :
      `app/Workspace` (`PaneContent`/`PaneSpec`/`PaneAssignment`/`Workspace`/`WorkspacesDocument`,
      avec sa suite jumelle `WorkspaceTests`, 6 cas, prévus en L2), `support/PreferencesStore`
      (`PreferencesDocument` seul, prévu en L5) et `cron/CronHistoryStore`
      (`CronHistoryEntry`/`CronHistoryDocument` seuls, base64 écrit à la main dans
      `support/Base64`, prévus en L5). Les magasins eux-mêmes (`WorkspaceStore`, `PreferencesStore`,
      `CronHistoryStore`) restent à leurs jalons d'origine — seuls les documents, types purs au sens
      de la règle 6, sont arrivés tôt.
- [ ] libvterm vendored dans `third_party/` *(repoussé en L1 : rien ne s'en sert avant)*
- [ ] `Logger` et `ProcessRunner` *(repoussés en L1 : ils reposent sur Qt, que `termix_core`
      n'a pas)*

**Sortie attendue** : `ctest` vert, aucune fenêtre. ✅
**Recette** : les deux suites couvrent les mêmes entrées pour chaque type pur. ✅
**État** : **287 tests au vert** (`cmake --preset debug`, `cmake --build --preset debug`,
`ctest --preset debug`), vérifiés sur macOS avec AppleClang 21 — `termix_core` étant sans Qt, il se
compile là où on se trouve. Les tests de citation shell (`ShellIntegrationTests.cpp`) exécutent un
vrai `/bin/sh` via `fork`/`exec` plutôt que de compter des apostrophes — même exigence que la suite
Swift : seule la restitution par un shell réel prouve qu'une évasion n'a pas eu lieu. Restent
`libvterm`, `Logger` et `ProcessRunner`, repoussés en L1 puisqu'ils dépendent de Qt.

## L1 — Terminal

- [x] `third_party/libvterm` vendored (0.3.3, MIT) — `include/`, `src/` et `LICENSE` seulement,
      `CMakeLists.txt` maison (upstream n'en fournit pas). Qt6 installé via `brew install qt6` pour
      pouvoir compiler et lancer l'app sur cette machine de développement, comme `termix_core` déjà
      vérifié sur macOS. `TERMIX_BUILD_APP` (défaut `ON`) sépare la cible Qt de `termix_core`.
- [x] `Pty` : `forkpty`, `$SHELL`, `TIOCSWINSZ`, `QSocketNotifier` en lecture *et* en écriture (un
      grand collage s'écoule sur plusieurs tours de boucle plutôt que de bloquer l'interface).
      Détection de sortie par EOF/EIO sur le maître, `waitpid` pour le code de sortie.
- [x] `VTermBridge` : callbacks de la couche `VTermScreen` (dégâts fusionnés par ligne,
      curseur, titre, cloche, redimensionnement, scrollback), `VTermStateFallbacks` pour l'OSC 7
      (libvterm ne le reconnaît pas nativement — confirmé en lisant `state.c`), traduction
      clavier/souris vers séquences via le callback de sortie de libvterm.
- [x] `Scrollback` : pile alimentée par `sb_pushline`/`sb_popline`, plafonnée à 10 000 lignes.
- [x] `TerminalWidget` : rendu `QPainter` sur les rectangles de dégâts, cache de glyphes (un masque
      blanc sur transparent par (codepoint, gras, italique), recoloré par composition
      `DestinationIn` — le calcul de police coûteux est caché, la teinte reste un calcul raster bon
      marché par cellule), palette xterm-256 (`XtermPalette`, type pur testé). Molette, sélection
      souris, copie presse-papiers.
- [x] Hook `onUserInput` retenant la frappe + `forward()` qui le court-circuite — porté tel quel
      depuis `TermixTerminalView.send`/`forward` (Swift), mais en deux méthodes séparées plutôt
      qu'un drapeau `isForwarding` : Qt donne deux points d'entrée distincts (le signal
      `outputReady` de `VTermBridge` pour la frappe générée, `forward()` en accès direct), pas
      besoin de ré-entrance sur une seule fonction `send`.
- [x] `TerminalSession` : états (`idle`/`running`/`exited`), titre et répertoire annoncés (OSC 0/2
      et OSC 7), environnement du shell (`TERM=xterm-256color`, locale UTF-8). `PaneKind` +
      `SSHTarget` portés au passage (`SSHTarget` manquait depuis L0). La vue est possédée par la
      session (`unique_ptr`), jamais l'inverse — même contrainte que côté Swift, pour la même
      raison : reconstruire la vue tuerait le processus.
- [x] `ProcessDirectory` : `readlink /proc/<pid>/cwd`.
- [x] `XtermPalette` : type pur (16 ANSI + cube 6×6×6 + rampe de gris), testé contre des valeurs
      xterm connues — pas d'équivalent Swift (SwiftTerm gère sa propre palette), donc pas de suite
      jumelle à porter, seulement une vérification contre la spec.

**Recette** : partielle. Vérifié avec un vrai shell (`zsh`, prompt `oh-my-zsh` avec glyphe Unicode),
couleurs 16/256, `ls -la` en couleur, frappe clavier, défilement plein écran, redimensionnement —
tous corrects. **Restent à vérifier** : `vim`/`htop`/`tmux` en continu, la sélection souris à la
souris réelle (le clic/glisser n'a été exercé que par code), et la mesure à 8 panes actifs — aucun
n'est encore assemblé dans une grille (L2). `Logger` et `ProcessRunner` (annoncés en L1 par le plan)
restent reportés : rien ne s'en sert encore, comme noté au 2026-08-05.

## L2 — Grille, persistance, workspaces

- [x] `GridWidget`, `GridDividerWidget`, focus clavier, zoom pane — `PaneWidget` recyclé d'un
      relayout à l'autre (Qt n'a pas l'identité de vue de SwiftUI `ForEach`) ; le glissement d'un
      séparateur rejoue depuis la disposition au moment du clic, comme côté Swift.
- [x] `LayoutStore`, `WorkspaceStore` — caches en mémoire adossés à `JsonStore`, mêmes signatures
      que côté Swift. `SessionManager` porté au passage (associe une `TerminalSession` par cellule).
- [x] `GridController` — équivalent réduit d'`AppState` : grille, sessions locales, focus, zoom,
      capture/ouverture de workspace. Panes orphelins **structurellement** en place
      (`std::unordered_map<Uuid, PaneSpec>`), mais toujours vides en pratique : sans `HostStore`
      (L3), toute cellule SSH d'un workspace importé devient orpheline — ce qui est littéralement
      vrai aujourd'hui, pas un bouchon.
- [ ] `SidebarWidget` — **repoussé**. Le fichier Swift (728 lignes) est dominé par les hôtes
      (recherche, catégories, menus « Se connecter à… ») qui n'existent pas avant L3 ; le construire
      maintenant obligerait à le refaire en grande partie. Un point d'entrée minimal existe déjà
      (menu Fichier → « Ouvrir une disposition/un workspace… », liste avec vignettes) pour que la
      recette L2 reste vérifiable sans lui.
- [x] `LayoutThumbnail` dessinée — utilisée dans les deux dialogues d'ouverture.
- [x] `QTabBar` par workspace, reprise du dernier workspace au lancement (`WorkspaceStore::mostRecent`).
      Chaque onglet garde son propre `GridController` vivant hors écran (`QStackedWidget`), comme un
      onglet de navigateur — pas de fenêtres séparées comme sur macOS (`PLAN_LINUX.md` retient
      `QTabBar` précisément pour ça.
- [x] Table des raccourcis `⌘X` → `Ctrl+Maj+X` — dressée, avec une résolution documentée au journal
      pour les paires qui ne se distinguaient que par ⇧ (voir plus bas). Vérifiée par clic direct sur
      l'app lancée ; les raccourcis clavier eux-mêmes restent à revérifier en dehors d'un script
      AppleScript (voir le journal).

**Recette** : partielle. Vérifié : scission verticale par clic, deux sessions locales indépendantes
qui démarrent chacune leur shell, focus et bordure d'accent corrects, onglets qui gardent des
grilles indépendantes. **Pas encore vérifié** : fusion en colonne pleine hauteur, séparateurs à la
souris, cycle complet enregistrement → relance → vignette (le mécanisme existe et compile, mais
n'a pas été rejoué de bout en bout) — repoussé faute de temps dans cette session, à faire avant de
considérer L2 clos.

## L3 — Hôtes SSH et canal de contrôle

- [x] `HostStore` (magasin, catégories, rebonds, `target()`, snapshot/adopt, 6 tests jumeaux) et
      `HostEditor` : fiche complète, réglages avancés repliés, validation par construction réelle de
      la ligne de commande
- [x] `ControlSocket` (`~/.termix/cm/`, `0700` vérifié à chaque usage, repli `/tmp`, limite
      `sun_path` 108) — 10 cas jumeaux de `ControlSocketTests.swift`
- [x] `ControlChannel` : `probe`, `run`, `write`, `disconnect` — sur `ProcessRunner`/`QProcess`,
      4 cas jumeaux qui lancent un vrai `ssh` sans jamais toucher au réseau
- [x] Dette L2→L3 : `TermixHost::forwardAgent` et `SSHCommandBuilder::requiresFreshControlMaster`
- [x] `ProcessDirectory` par `/proc/<pid>/cwd` *(porté dès L0)*
- [x] `SidebarWidget` : quatre sections (Workspaces, Hôtes, Dispositions, Problèmes) repliables et
      persistées, recherche `FuzzyMatch` sur toutes, menus contextuels par section. La section
      Snippets arrive avec L5.
- [x] Rouverture des cellules SSH d'un workspace (`GridController::setHostResolver`)
- [x] Détection de sortie, backoff (1/2/4/8/15/30 s, 5 échecs puis arrêt), `cd` vers le dernier
      cwd connu rejoué dans la commande distante
- [x] `SleepWatcher` : QtDBus `PrepareForSleep`, repli silencieux — **branchement vérifié sur une
      vraie machine Linux avec logind** (`SleepWatcherTests`)
- [x] Marquage production (bordure rouge 2 px permanente, en-tête teinté, gras dans la sidebar) et
      feuille d'intégration shell (`ShellIntegrationDialog`, commande insérée sans être validée)
- [x] Catégories : `categories()`, `hostsIn()`, `setCategory()`, `renameCategory()`,
      `clearCategory()`, saisie normalisée à l'entrée du magasin (une catégorie d'espaces n'existe
      jamais)
- [x] Champ « Catégorie » dans l'éditeur de fiche (`QCompleter`), sous-menu du menu contextuel,
      page « Catégories » des réglages (renommer, dissoudre — aucune fiche supprimée), et
      groupement par catégorie des menus « Se connecter à… » et « Réassigner à… » (`ui/HostMenu`)

**L3 terminé le 2026-08-28**, à trois points de recette près qui exigent une vraie machine Linux et
un hôte SSH joignable : le multiplexage avec un maître vivant (`-O check` positif), le `kill -9` du
`ssh` suivi de la reconnexion, et la suspension/réveil par `SleepWatcher`. Tout le reste est vérifié
à l'écran — voir les entrées du journal des 27 et 28 août.

**Recette** : socket en `0700` ✅, multiplexage réel avec un maître vivant ✅ *(vérifié en VM et
maintenant en CI)*, `kill -9` du ssh → reconnexion ⏳ *(le backoff est éprouvé, pas le `kill -9`)*,
suspension puis réveil → branchement logind vérifié ✅, réception d'un vrai `PrepareForSleep` ⏳.
Deux hôtes rangés dans « Acme », un laissé libre : groupes corrects ✅, repli qui survit à un
redémarrage ✅, puis toutes les catégories vidées → la liste redevient plate ✅.

## L4 — SFTP, transferts, édition distante

- [x] `SFTPTransport` sur `QProcess` (`ssh -s <hôte> sftp`), réassemblage du flux — éprouvé
      contre un vrai `sftp-server` local (6 cas, suite propre à Linux)
- [x] `SFTPService` : list, read/write, mkdir, realpath, rename, remove, chmod, upload/download
      avec avancement et annulation, transferts de dossiers récursifs (9 cas)
- [x] `FileBrowserWidget` deux volets + `TransferQueue` (7 cas) + `FileBrowserModel` (7 cas)
- [~] Drag & drop `text/uri-list` **vers le volet distant** fait. Vers un **pane SSH** à faire.
- [x] `RemoteEditSession` : `QFileSystemWatcher` réarmé, `$VISUAL`/`$EDITOR`/`xdg-open`, conflit
      à trois issues — les trois éprouvées contre un vrai serveur (7 cas)

**Recette** : celle de J3.

## L5 — Fonctions de confort

- [ ] Snippets, `SnippetStore`, éditeur
- [ ] Palette de commandes
- [ ] `InputBroadcaster` : bandeau, sortie sur Échap
- [ ] `DangerGuard` branché + panneau de réglages
- [ ] Confirmations production, toasts
- [ ] Recherche dans le scrollback avec surlignage
- [ ] Tâches planifiées : `CronService`, `SchedulerWidget`, `EntryEditor`, `CronHistoryStore`

**Recette** : celles de J4 et J5.

## L6 — Échange de configuration

*Ajouté au plan le 2026-08-06, en écho au J6 macOS. `ConfigArchive` étant porté en L0, il ne reste
ici que l'interface et les magasins.*

- [ ] `snapshot()` / `adopt()` sur les six magasins
- [ ] `ConfigTransfer` : charge les six magasins avant de photographier — `CronHistoryStore` n'est
      lu que par la fenêtre du planificateur, un export sans elle partirait avec un historique vide
- [ ] Menu Fichier : « Exporter la configuration… », « Importer une configuration… », `QFileDialog`
- [ ] Page « Données » des réglages : mêmes actions, chemin de `$XDG_CONFIG_HOME/termix`, ouverture
      dans le gestionnaire de fichiers
- [ ] Dialogue de résumé : Fusionner / Remplacer, comptes par document, et en remplacement le nombre
      de panes ouverts qui perdront leur fiche d'hôte. Rien ne s'écrit avant validation
- [ ] Un hôte disparu rend son pane orphelin, **sans tuer la session** (mécanisme de L2)

**Sortie attendue** : une configuration transportable d'une machine et d'une plateforme à l'autre en
un fichier.
**Recette** : exporter depuis macOS, importer sur Linux en Fusionner puis en Remplacer, réexporter,
réimporter sur le Mac — tout identique dans les deux sens. Puis importer une archive dont le
`schemaVersion` a été mis à 99 : message d'erreur présentable, fichiers du dossier inchangés.

---

## Journal des décisions

### 2026-08-05 — Qt6 + libvterm plutôt qu'un widget terminal tout fait

QTermWidget aurait fait gagner des semaines mais est en **GPL-2.0** : il contaminerait la licence.
VTE est LGPL donc utilisable, mais impose sa boîte — intercepter les frappes avant le PTY et lire
les OSC arbitraires y est bridé, or c'est exactement ce dont `InputBroadcaster`, `DangerGuard` et
`OSC7Parser` ont besoin. libvterm (MIT) ne fait que l'automate VT et laisse le contrôle total ; le
prix est d'écrire le rendu, le scrollback, la sélection et la recherche. Ce coût est placé en L1,
tôt, pour que l'inconnue soit levée avant qu'on empile la grille et le SFTP par-dessus.

### 2026-08-05 — Une seule boucle d'événements, celle de Qt

Le code Swift emploie des `actor` et `async/await`, mais tout revient au `MainActor` : la
concurrence y sert à ne pas bloquer l'UI, pas à paralléliser. `QProcess`, `QSocketNotifier` et les
signaux/slots couvrent le même besoin sans second runtime ni thread worker, et suppriment une
classe entière de bugs de durée de vie d'objet. Écarté : coroutines C++20 + Asio, qui auraient
permis un portage plus littéral du code `async` mais imposaient de marier deux boucles d'événements.

### 2026-08-05 — Dates en ISO-8601, des deux côtés

`JSONStore` n'installait aucune `dateEncodingStrategy` : `Date` partait en `Double` depuis l'époque
de référence d'Apple (2001). Reproduire ce décalage en C++ aurait marché, mais aurait gravé un
détail Apple dans un format censé être neutre, à repayer à chaque nouveau champ date. La parité des
formats étant l'objectif, on passe les deux implémentations en ISO-8601 avec un décodage tolérant à
l'ancienne forme.

### 2026-08-05 — Tout dans `$XDG_CONFIG_HOME/termix`

XDG distingue config, data et cache ; on ne suit pas cette distinction. La parité des formats n'a
d'intérêt que si le dossier se copie d'une machine à l'autre d'un seul bloc, comme le fait
`Application Support/Termix` côté macOS. Un dossier, une sauvegarde.

### 2026-08-05 — `termix_core` est sans Qt, et c'est délibéré

Les types purs se compilent et s'éprouvent n'importe où, y compris sur le Mac qui porte l'autre
implémentation : `brew install cmake ninja` a suffi pour jouer toute la suite L0 en local, sans Qt
ni machine Linux. Conséquence de découpage : `Logger` (QLoggingCategory) et `ProcessRunner`
(QProcess) ne peuvent pas être dans `termix_core` et glissent en L1, avec l'application. Le plan les
annonçait en L0 — c'est le seul écart, et il va dans le bon sens.

### 2026-08-05 — Le `(?i)` de `DangerGuard` devra être traité à la main

`NSRegularExpression` accepte les drapeaux en ligne : deux motifs livrés commencent par `(?i)`
(`diskutil-erase` et `sql-drop`). `std::regex` en grammaire ECMAScript ne les connaît pas — la
casse ne s'y règle que par `std::regex::icase` à la construction. Comme les motifs sont **stockés
tels quels dans `preferences.json`**, un fichier partagé entre les deux implémentations, il est
exclu de les réécrire : c'est au portage C++ de reconnaître un préfixe `(?i)`, de le retirer et de
poser `icase`. Les lookaheads, `\b`, `\s` et `\S`, eux, passent tels quels en ECMAScript.

### 2026-08-05 — Champs optionnels : omis, jamais `null`

Le `Codable` synthétisé par Swift utilise `encodeIfPresent`/`decodeIfPresent` pour toute propriété
`Optional` : un champ `nil` est **absent** du JSON, pas écrit `null`. Confirmé sur les fixtures
figées (`hosts.json` schéma 1 n'a ni `proxyJumpID`, ni `lastConnected`, ni `note` pour un hôte qui
n'en a pas). `DangerRule` et `TermixHost` suivent la même règle côté C++ (`setIfPresent`/
`getIfPresent` dans `TermixHost.cpp`) — sans ça, un fichier écrit par une implémentation serait
truffé de `null` que l'autre n'attend pas, même si elle saurait les lire.

### 2026-08-05 — Pas encore de type `Date` propre

`TermixHost.lastConnected` est un `std::string` (ISO-8601), pas un type date structuré : construire
un type `Date`/`Calendar` correct (fuseaux, calculs) n'a de sens qu'au moment de porter
`CronExpression`, qui en a réellement besoin pour ses calculs d'horaires. Pour un champ qui ne sert
qu'à trier et afficher, une chaîne suffit et round-trippe à l'identique. À revisiter quand
`CronExpression` arrivera.

### 2026-08-05 — `ShellIntegration` transcrit, vérifié octet pour octet

Pas dans la liste des 11 types purs, mais `SSHCommandBuilder.arguments()` en dépend directement
(`resumeCommand`) : sans lui, impossible de porter fidèlement le `cd` de reprise. Les chaînes
générées (`snippet`, `installCommand`) contiennent des échappements shell délicats (`\033`, `%%%02X`,
la conversion `\n` → `; ` de `installCommand`) qu'une simple relecture du source Swift risquait de
mal transcrire. Vérifié en ajoutant un test temporaire côté Swift qui imprime ces chaînes encodées
en base64, joué une fois via `xcodebuild test`, puis supprimé — les constantes C++ sont recopiées
depuis cette sortie confirmée, pas depuis une nouvelle lecture du texte source.

### 2026-08-05 — `ControlEndpoint` seul, `ControlChannel` (l'acteur) attend L3

`ControlChannel.swift` contient deux choses : `ControlEndpoint` (une struct pure, construction de
lignes de commande) et l'acteur `ControlChannel` qui ouvre réellement le canal (`probe`, `run`,
`write`, sur `Process`/`DispatchIO`). Seule la struct pure entre dans L0 ; l'acteur, qui a besoin de
`QProcess`, reste prévu pour L3 comme le plan le disait déjà. Le fichier `ssh/ControlChannel.hpp`
existe donc déjà mais restera à compléter.

### 2026-08-05 — `GridCloseOutcome` en `std::variant`, pas en struct à drapeau

Swift l'exprime en `enum` à cas associés (`.removed(layout:absorbedBy:)` / `.vacated`) : le C++
utilise `std::variant<Removed, Vacated>` plutôt qu'une struct avec un booléen et des champs
optionnels — ça interdit par construction l'état incohérent « vacated mais avec une disposition »,
qu'un flag+champs optionnels aurait laissé possible.

### 2026-08-05 — `max(by:)` d'un ordre total, sans ambiguïté de premier/dernier

`GridEngine.neighbour` en Swift utilise `candidates.max { ... }` avec un comparateur qui départage
déjà les égalités de recouvrement par la position de départ. Deux candidats ne peuvent être
réellement à égalité sur ce critère composé que s'ils occupent exactement la même tranche — ce qui
n'arrive jamais entre deux cellules distinctes d'un pavage valide. La question « `max(by:)` rend-il
le premier ou le dernier maximum ? » (la documentation Swift n'est pas limpide là-dessus) ne se pose
donc pas en pratique : la boucle C++ qui reconstruit le même ordre total donne le même résultat quel
que soit l'ordre d'itération.

### Piège rencontré : durée de vie d'un `std::variant` temporaire

Première version du test de propriété : `std::get_if<Removed>(&GridEngine::close(...))` dans la
condition d'un `if`. Le temporaire renvoyé par `close()` ne survit pas au-delà du point-virgule de
la condition — le pointeur obtenu pointerait dans le corps du `if` sur une mémoire déjà détruite.
Corrigé avec la forme `if (auto outcome = close(...); auto* removed = std::get_if<...>(&outcome))`,
qui donne à `outcome` la durée de vie du `if` tout entier. Aucun des tests précédents (qui nomment
`outcome` sur sa propre ligne avant de le sonder) n'avait ce problème ; à surveiller si ce raccourci
revient ailleurs dans le port.

### 2026-08-05 — La migration de schéma vient de la reconstruction, pas de la réécriture

Piège découvert en écrivant le test de migration : réenregistrer tel quel un document qu'on vient de
décoder **ne migre rien**, ni côté Swift ni côté C++ — le décodeur restitue fidèlement le
`schemaVersion` lu (1), et le réécrire produirait de nouveau un fichier en schéma 1. La migration
vient d'ailleurs : `HostStore.persist()` (Swift) ne réenregistre jamais l'objet décodé, il
reconstruit un `HostsDocument(hosts: hosts)` **neuf** à partir du tableau qu'il garde en mémoire —
et c'est l'initialiseur par défaut (`schemaVersion = currentSchemaVersion`) de ce nouvel objet qui
porte la migration. Le test C++ imitait d'abord l'erreur (réenregistrer le document chargé tel
quel) ; corrigé pour reconstruire un document neuf à partir du contenu, comme le fait réellement
`HostStore`.

### 2026-08-05 — `support/JsonDate.hpp` : un lecteur de date tolérant, partagé

`TermixHost.lastConnected` est un `std::string` (ISO-8601), pas un type `Date`. Lire un ancien
fichier de schéma 1 où ce champ est un nombre (l'époque de référence d'Apple) aurait fait échouer
une lecture `std::string` nue. `readOptionalDate()` (dans `support/JsonDate.hpp`, réutilisable par
`Workspace` et `CronHistoryEntry` quand ils seront portés) accepte les deux formes et rend toujours
la forme ISO-8601 normalisée — la migration a donc lieu au moment de la lecture, pas de l'écriture.

### 2026-08-05 — TZ + mktime plutôt qu'une bibliothèque de fuseaux

CronExpression::next() a besoin d'un vrai calcul calendaire avec changements d'heure
(Europe/Paris). std::chrono::zoned_time (C++20) exigerait une base de données de fuseaux que
GCC 12/13 et les libc++ visées n'embarquent pas encore de façon fiable. Solution retenue : basculer
temporairement la variable d'environnement TZ du processus (setenv + tzset), puis utiliser
mktime/localtime_r, qui lisent alors la même base IANA (/usr/share/zoneinfo) que Foundation sur
Darwin. Aucune dépendance nouvelle, comportement identique sur les cas testés (printemps, automne,
29 février, date impossible).

Trouvé en écrivant le test : `sentence[0] = toupper(...)` ne capitalise pas un "à" (deux octets
UTF-8, 0xC3 0xA0) — toupper() ne voit que le premier octet. `capitalizeFirst()` traite ce cas
précis (0xC3 0xA0 -> 0xC3 0x80) en plus de l'ASCII, seul accent qui apparaît en tête d'une phrase
générée ici.

### 2026-08-06 — `hosts.json` en version 3 côté macOS, le C++ reste en 2 pour l'instant

Les catégories d'hôtes ajoutent un champ facultatif à la fiche. Deux façons de le faire passer : le
laisser en schéma 2, puisque les deux décodeurs ignorent les clés qu'ils ne connaissent pas ; ou
incrémenter.

Laisser en 2 était la voie douce, et elle est piégée. Une version qui ignore `category` relit le
fichier sans broncher, puis le réécrit **sans** le champ à la première modification : les catégories
disparaissent sans un mot. C'est exactement le scénario que la règle du `schemaVersion` — « un
schéma supérieur fait refuser la lecture, jamais réécrire par-dessus » — existe pour empêcher. Donc
version 3.

Reste que la parité de formats est rompue en attendant : `JsonStore::load` refuse un `hosts.json`
écrit par macOS, et le premier test de « Vérification de la parité » échoue. L'écart est assumé
parce qu'il ne coûte rien aujourd'hui — il n'existe ni `HostStore` C++ ni application Linux, donc
rien ici ne lit un `hosts.json` réel. Il est inscrit en L0 avec le drapeau `[!]`, et **il doit être
soldé avant le premier `HostStore` C++**, sous peine de faire perdre des données à quelqu'un qui
copierait son dossier d'un Mac.

### 2026-08-06 — L'archive de configuration porte un numéro de schéma par section

Un seul numéro pour l'archive entière aurait obligé chaque implémentation à connaître la table
« archive v1 ⇒ hosts v3, workspaces v2, snippets v1, … » pour savoir quoi faire de chaque section :
une table à tenir à jour des deux côtés, et à faire diverger tôt ou tard. En laissant chaque section
porter le `schemaVersion` de son propre document, l'implémentation Linux lit un numéro qu'elle sait
déjà interpréter, avec le code qu'elle a déjà — `JsonStore` sonde exactement ce champ-là.

Corollaire appliqué des deux côtés : un numéro trop récent, sur l'archive **ou** sur n'importe
laquelle de ses sections, fait échouer l'import en entier, avant la moindre écriture. Un import
partiellement appliqué serait pire qu'un import refusé : l'utilisateur ne saurait pas où il en est.

### 2026-08-06 — Les catégories sont dérivées, ce qui évite un magasin de plus

Aucune entité `HostCategory` : la liste des catégories se calcule à partir des fiches. Côté C++,
c'est ce qui évite d'ajouter une collection à `HostStore`, un balayage d'orphelins à chaque
suppression — on en fait déjà un pour `proxyJumpID` —, et un dialogue de création. Le prix à payer
est un renommage qui touche N fiches, encapsulé dans `renameCategory()` et écrit en une seule fois.

Un point à ne pas rater à la transcription : la normalisation se fait **à l'entrée du magasin**, pas
seulement dans le mutateur dédié. Côté Swift, l'oublier dans `save()` laissait passer une catégorie
faite d'espaces, qui apparaissait alors comme un groupe au nom vide dans la barre latérale — c'est un
test de `HostStoreTests` qui l'a rattrapé.

### 2026-08-06 — SHA-256 et base64 écrits à la main

`CrontabDocument.sha256` et `CronHistoryEntry.content` ont chacun besoin d'un codec que la
bibliothèque standard C++20 ne fournit pas. Ajouter OpenSSL/libcrypto pour ces deux usages aurait
introduit une dépendance système (headers, `pkg-config`, une version par distribution) pour une
poignée de lignes d'algorithme public et stable. Écrits à la main dans `support/Sha256` et
`support/Base64`, vérifiés contre `shasum -a 256` et des vecteurs base64 avec et sans remplissage.
Aucun des deux n'a de suite Swift jumelle à porter : ce sont des primitives, pas des types métier —
la parité se vérifie par la valeur produite (le condensé `sha256sum`, le `content` en base64 des
fixtures figées de `CronHistoryStoreTests.swift`), pas par un fichier de cas à cas.

### 2026-08-06 — `ConfigArchive::decoded` devient une fonction libre

Un premier jet gardait `decoded(from:)` comme méthode statique de `ConfigArchive`, à l'image du
Swift. Ça ne compile pas : elle rend `Result<ConfigArchive, ArchiveError>`, et `Result<T, E>` stocke
un `T` par valeur (`std::variant<Held, Failure<E>>` où `Held` contient un `T`) — instancier ce type
exige que `ConfigArchive` soit complet, ce qu'il n'est pas encore à l'intérieur de sa propre
définition. Contourné en sortant `decoded` de la classe : `decodeConfigArchive(text)`, fonction libre
déclarée après la définition complète de `ConfigArchive`. Le même problème guettait
`Documents::validate() -> ArchiveError?` ; réglé en amont en faisant passer la définition
d'`ArchiveError` **avant** celle de `ConfigArchive` dans le fichier, puisque `std::optional<ArchiveError>`
n'a besoin que d'`ArchiveError` complet, pas de `ConfigArchive`.

### 2026-08-06 — `PaneContent` en classe à étiquette, pas en `std::variant`

`GridCloseOutcome::Outcome` (L0, plus tôt) est un `std::variant` parce qu'il ne sert jamais qu'en
retour de fonction, jamais sérialisé. `PaneContent`, lui, doit s'écrire `{"localShell": {}}` ou
`{"ssh": {"hostID": "..."}}` — la forme que produit l'énumération `Codable` à cas associés de Swift.
Sérialiser un `std::variant<LocalShell, Ssh>` en JSON marche, mais son `to_json`/`from_json` ne se
trouve par ADL que dans l'espace de noms des alternatives, pas dans `termix` directement : lisible
mais indirect. Une petite classe avec un `enum Kind` et un `optional<Uuid>` interne, deux fabriques
statiques (`localShell()`, `ssh(hostID)`) et un constructeur par défaut (requis par
`nlohmann::json::get<T>()`, qui construit `T` puis appelle `from_json`) reste dans `termix`
directement et se lit à l'appel comme les cas Swift.

### 2026-08-06 — `Workspace`, `PreferencesDocument`, `CronHistoryEntry` : le document arrive avant le magasin

`ConfigArchive` référence les six documents dans leur **forme réelle** — c'est un fichier que macOS
écrit déjà en production, la parité de formats (règle 1 de la racine) ne tolère pas un bouchon
« section opaque » en attendant L2/L5. Les trois types manquants ont donc été portés maintenant,
mais strictement le document (structs + `to_json`/`from_json`), jamais le magasin (`WorkspaceStore`,
`PreferencesStore`, `CronHistoryStore` restent à leurs jalons — chargement, fusion des règles
livrées, purge des versions, tout ce qui touche `JSONStore` en continu et un `@Observable`). Seul
`Workspace` a reçu une suite de tests jumelle complète (`WorkspaceTests`, y compris le format figé de
schéma 1) : `WorkspaceTests.swift` existe déjà côté macOS et teste le type pur, pas le magasin.
`PreferencesDocument` et `CronHistoryEntry` n'ont pas d'équivalent — leurs suites Swift
(`PreferencesStoreTests`, `CronHistoryStoreTests`) sont entièrement des tests de magasin, hors de
portée avant L5.

### 2026-08-06 — `TerminalWidget` possède `Pty` et `VTermBridge`, `TerminalSession` possède `TerminalWidget`

Côté Swift, `LocalProcessTerminalView` (SwiftTerm) possède déjà le PTY et l'émulateur ; `TermixTerminalView`
l'habille, et `TerminalSession` garde cette vue (`let view = TermixTerminalView(...)`) plutôt que
l'inverse — précisément pour qu'un rebuild SwiftUI ne tue jamais le processus. Sans bibliothèque
toute faite côté Linux, la même hiérarchie se reconstruit à la main : `TerminalWidget` fait le
travail que SwiftTerm faisait (PTY, émulation, rendu), `TerminalSession` la garde dans un
`std::unique_ptr` et ne la reconstruit jamais.

Piège Qt propre à ce choix : `QMainWindow::setCentralWidget()` reparente la vue en tant qu'enfant
`QObject` de la fenêtre — si `TerminalSession` était *aussi* un enfant `QObject` de cette même
fenêtre, l'ordre de destruction des enfants Qt (non garanti) pourrait tenter de détruire deux fois
la même `TerminalWidget`. Réglé en gardant `TerminalSession` hors de l'arbre `QObject` de la
fenêtre (un `std::unique_ptr` local dans `main()`, déclaré après la fenêtre pour se détruire avant
elle à la sortie de la portée — ordre C++ standard, pas une hypothèse sur Qt). Un futur magasin de
sessions (L2) devra respecter la même règle : détruire les sessions avant leur conteneur graphique.

### 2026-08-06 — Cache de glyphes : un masque blanc, recoloré par composition

Mettre en cache un bitmap par (glyphe, couleur exacte) exploserait avec le vrai couleur (16M
combinaisons possibles en RGB direct). À la place, `glyphMask()` cache un masque blanc sur
transparent par (point de code, gras, italique) — c'est le rendu de police (hinting, shaping) qui
coûte, pas la couleur. Au moment de peindre, une petite image de la taille d'une cellule est remplie
de la couleur voulue puis composée avec `CompositionMode_DestinationIn` contre le masque : l'étape
coûteuse est en cache, la teinte par cellule reste un calcul raster bon marché. Non optimisé plus
loin (pas de cache par (glyphe, couleur)) faute de nécessité mesurée — à revisiter si le profilage
à 8 panes (recette encore à faire) le justifie.

### 2026-08-06 — Ctrl+lettre : envoyer la lettre de base, pas l'octet de contrôle de Qt

`QKeyEvent::text()` pour Ctrl+C rend déjà `"\x03"` sur la plupart des plateformes — mais
`vterm_keyboard_unichar` (lu dans `keyboard.c`) attend la lettre de base (`'c'`) accompagnée de
`VTERM_MOD_CTRL`, et calcule lui-même l'octet de contrôle (`c &= 0x1f`). C'est nécessaire pour les
cas qu'il route en CSI-u (Ctrl-I/J/M/[, qui collident sinon avec Tab/Entrée/Échap) : lui donner
directement l'octet déjà réduit par Qt les casserait. `TerminalWidget::keyPressEvent` détecte donc
Ctrl+A..Z spécifiquement et envoie la lettre minuscule, pas `event->text()` ; tout le reste (Ctrl
sur la ponctuation) passe par le texte de Qt tel quel, non revérifié — lacune connue, à combler si
un cas réel remonte.

### 2026-08-06 — `SSHTarget` manquait, ajouté à `ssh/TermixHost.hpp`

`PaneKind::ssh(SSHTarget)` (nécessaire à `TerminalSession`) référence un type qui existe côté Swift
(`SSH/TermixHost.swift`) mais n'avait jamais été porté — L0 s'était arrêté à `TermixHost` et
`HostsDocument`. Ajouté au même fichier, sans sérialisation JSON (il ne l'est pas non plus côté
Swift : « Tout ce qu'il faut pour lancer une session, figé au moment de l'ouverture », jamais écrit
sur disque).

### 2026-08-06 — Recette L1 partielle, faute de grille pour l'exercer pleinement

Vérifié avec un vrai shell interactif (`zsh`/`oh-my-zsh`, glyphe Unicode `➜`, couleurs 16 et 256,
`ls -la` en couleur, frappe clavier, redimensionnement) — tout correct. `vim`/`htop`/`tmux` en
continu, la sélection à la souris réelle (exercée par code via `System Events`, jamais à la souris
physique) et la mesure à 8 panes actifs restent à faire : le second suppose une grille pour ouvrir
8 panes à la fois, qui n'existe qu'à partir de L2. Assumé : le risque principal de L1 (le pipeline
PTY → libvterm → rendu) est levé, ce qui restait est une question de volume, pas de correction.

### 2026-08-06 — Raccourcis : `⌘⇧X` perd son ⇧ dans `Ctrl+Maj+X`, résolu avec Alt

La règle `⌘X → Ctrl+Maj+X` (« sans exception ») ne dit rien du sort des raccourcis qui combinaient
déjà ⌘ et ⇧ côté macOS — `⌘S` (enregistrer la disposition) et `⌘⇧S` (enregistrer le workspace) sont
deux raccourcis distincts qui, appliqués littéralement, tomberaient tous les deux sur
`Ctrl+Maj+S` : le ⇧ d'origine et le Maj introduit par la substitution occupent la même touche.
Même collision pour `⌘D`/`⌘⇧D` (scinder vertical/horizontal). Résolu en réservant Alt pour porter
le modificateur macOS supplémentaire — jamais utilisé pour ces raccourcis-là côté macOS, donc sans
collision possible : `Ctrl+Maj+S` (disposition) / `Ctrl+Maj+Alt+S` (workspace),
`Ctrl+Maj+D` (vertical) / `Ctrl+Maj+Alt+D` (horizontal). Les raccourcis `⌘⌥X` (déplacer le focus)
gardent leur correspondance directe Option→Alt, sans ambiguïté puisqu'aucun n'a de variante `⌘⇧X`
concurrente pour la même lettre. Un vrai point de friction attend L5 : `⌘⇧I` (diffuser à tous) et
`⌘⌥I` (mettre ce pane en écoute) collideraient tous les deux sur `Ctrl+Maj+Alt+I` sous ce schéma —
à trancher quand `InputBroadcaster` sera branché, pas avant.

### 2026-08-06 — `PaneWidget` emprunte le terminal, ne le possède jamais

`TerminalWidget` reste possédé par sa `TerminalSession` (`std::unique_ptr`, décision du 2026-08-06
sur L1). `PaneWidget` l'insère dans son layout via `contentLayout_->addWidget(...)`, ce qui le
reparente au sens Qt — mais son destructeur commence toujours par
`terminalWidget_->setParent(nullptr)` avant de se détruire lui-même, pour qu'un `PaneWidget` recyclé
ou détruit (fusion de cellules, changement de disposition) ne déclenche jamais une double
destruction du terminal. `GridWidget` suit la même discipline : il recycle les `PaneWidget`
existants d'un relayout à l'autre plutôt que de tout reconstruire, et ne détruit que ceux dont la
cellule a réellement disparu de `GridLayout`.

### 2026-08-06 — `SidebarWidget` repoussé, pas oublié

`SidebarView.swift` fait 728 lignes, et l'essentiel — recherche d'hôtes, catégories, menus
« Se connecter à… » — n'a de sens qu'une fois `HostStore` posé (L3). Le construire maintenant aurait
signifié soit une coquille vide qu'il faudrait rouvrir intégralement à L3, soit anticiper des
décisions de L3 avant d'y être. La section « Dispositions » de la sidebar (la seule pertinente à
L2) est sortie sous une forme minimale — deux dialogues (`QListWidget` + `LayoutThumbnail` par
ligne) accessibles depuis le menu Fichier — plutôt que dans un panneau latéral permanent. Revisiter
à L3 : la vraie sidebar remplacera probablement ces dialogues plutôt que de coexister avec eux.

### 2026-08-06 — Onglets : `QStackedWidget`, pas de fenêtres séparées

macOS ouvre un workspace par fenêtre (`WindowGroup(for: UUID)`), les onglets natifs n'étant qu'une
présentation de plusieurs fenêtres par `NSWindow.tabbingMode`. `PLAN_LINUX.md` retient `QTabBar`
« dans la fenêtre » comme correspondance Linux — ce qui change la nature de la structure : un seul
`GridController` par onglet, tous vivants simultanément dans un `QStackedWidget`, `QTabBar` ne
pilotant que l'index visible. Changer d'onglet ne doit jamais couper un shell qui tourne, exactement
comme un onglet de navigateur — vérifié en ouvrant un second onglet et en confirmant que le premier
garde sa session.

### 2026-08-06 — Un incident de test non reproduit : ne pas suivre `System Events keystroke` à la lettre

Un lancement de l'app a affiché trois panes (deux scissions) sans qu'aucun clic n'ait été fait,
juste après une séquence de test qui enchaînait activation de fenêtre et capture d'écran. Un
`qWarning` temporaire dans `GridController::split()` n'a plus rien affiché sur trois tentatives de
reproduction propres (aucun appel), et un clic délibéré sur le bouton de scission a produit
exactly une scission, comme attendu. Hypothèse retenue, sans certitude : `osascript … keystroke`
envoyé globalement (sans cibler l'app) pendant les tests L1 précédents (`echo`, `vim`) a pu laisser
des touches modificatrices en attente que macOS a redistribuées à la fenêtre nouvellement
activée. Pas de correction de code — rien à corriger sans reproduction — mais un avertissement pour
la suite : préférer `click at {x,y}` (ciblé, vérifié fiable) à `keystroke` global pour scripter des
raccourcis clavier, et vérifier les raccourcis Ctrl+Maj+X une fois à la main, hors script, avant de
les considérer acquis.

### 2026-08-27 — À rattraper : `TermixHost::forwardAgent` et le renouvellement du maître

Ajouté côté macOS ce jour, à porter tel quel quand le code Linux reviendra (voir `progress.md`
pour le pourquoi complet) :

- `TermixHost::forwardAgent`, **facultatif à la lecture et vrai par défaut** — une fiche sans le
  champ transfère l'agent. `HostsDocument` reste en schéma 3, délibérément.
- `SSHCommandBuilder` pose `-o ForwardAgent=yes|no` sur **toutes** les sessions, après les
  `extraOptions`, jamais omis : le maître de multiplexage fige la valeur qu'il avait à sa naissance
  et l'impose ensuite à tout ce qui s'y greffe.
- `SSHCommandBuilder::requiresFreshControlMaster` + l'envoi de `-O exit` depuis `HostStore::save`.
- Tests jumeaux de `SSHCommandBuilderTests.swift` (transfert explicite, `no` énoncé et non omis,
  `extraOptions` prioritaires, renouvellement du maître) et de `TermixHostTests.swift` (fiche
  d'avant l'option relue cochée, aller-retour JSON).

### 2026-08-27 — `linux/` restauré, puis une vraie passe de design

Le dossier avait disparu au « ménage » (`d13bbd6`). Il est revenu à l'identique depuis `fe0af95`
(commit `487ee41`) : L0–L2, 292 tests, rien de modifié. La question qui a déclenché tout ça était
« un portage Java ne serait-il pas plus simple ? » — non, et pour une raison qui vaut d'être notée :
Java simplifierait la moitié qui se transpose déjà littéralement (types purs, `ssh`, SFTP sur tubes)
et **compliquerait celle qui était le seul vrai risque du projet**. Pas de PTY dans le JDK (donc
pty4j en natif, ou `forkpty` par FFM avec un `fork` dans une JVM multithreadée), libvterm à traverser
en FFM/JNA sur le chemin chaud, ou JediTerm qui impose sa boîte exactement comme VTE — or il faut
intercepter les frappes *avant* le PTY et lire les OSC arbitraires. Le vrai grief n'était pas le
C++ : c'était que le chrome n'avait jamais été dessiné.

Constat de départ, vérifié : `git grep -E 'setStyleSheet|QPalette|QIcon|QSvg' -- linux/src` ne
renvoyait **rien**, aucun `.qss` ni ressource, et les boutons d'en-tête étaient les caractères
`│ ─ ×` en gras 15pt. Le chrome prenait donc Breeze/Adwaita brut, sans structure ni signal de focus.

Direction retenue : **suivre le thème système**, conformément au tableau de décisions de
`PLAN_LINUX.md`. `ui/Theme` dérive tout de la `QPalette` et Termix ne fixe aucune couleur. Ce type
n'a pas de jumeau Swift, et c'est normal : il joue le rôle que SwiftUI remplit tout seul avec ses
couleurs sémantiques (`Color(nsColor: .separatorColor)` et compagnie).

Décisions prises en chemin, toutes vérifiées à l'écran :

- **Le pane actif reprend `Highlight`/`HighlightedText`.** Deux teintes plus douces ont été essayées
  avant (accent mélangé à 16 %, puis à 35 %) : en thème clair le pane actif paraissait plus *pâle*
  que l'inactif, soit exactement l'inverse du message. `Highlight` est la seule paire dont le thème
  garantit le contraste, et c'est précisément ce qu'elle veut dire.
- **Les coins arrondis des panes sautent.** `PaneWidget` dessinait un `drawRoundedRect` de rayon 6,
  mais Qt ne sait pas clipper des enfants sur un rectangle arrondi sans `setMask` (crénelé) : le
  terminal, qui peint son propre fond noir carré, débordait aux quatre coins. Bordure droite,
  1 px, propre en HiDPI.
- **Le séparateur reste invisible au repos.** Les bordures de panes délimitent déjà ; un trait de
  plus dans la gouttière en ferait trois côte à côte. L'affordance au repos, c'est le curseur de
  redimensionnement ; au survol, une pastille de 3 px en accent.
- **`GridWidget` peint un fond creusé.** Sans lui la gouttière de 8 px laissait passer la couleur de
  fenêtre — une grille de traits blancs entre des terminaux noirs, en thème clair.
- **Les icônes sont dessinées au `QPainter`** (`ui/IconButton`) plutôt que posées en ressource :
  rien à embarquer, et le trait suit la palette et l'échelle de l'écran. Le thème fournit les
  couleurs (`Theme::IconColors`), le bouton ne fait que peindre.
- **Les tailles de police se dérivent de celle de l'application**, jamais fixées en points : c'est
  ce qui fait suivre l'échelle de texte du bureau.

Reste volontairement de côté : en thème **clair**, le chrome clair contre un terminal noir tranche
toujours. C'est la conséquence assumée de « suivre le thème système » ; le vrai remède est le bloc
`terminal` de `preferences.json` (L5), qui donnera ses couleurs au terminal.

### 2026-08-27 — Fermer un pane plantait, découvert en testant le design

Segfault reproductible au premier essai : scinder deux fois, fermer. `GridController::close` appelle
`sessions_.discard()`, qui détruit la `TerminalSession` et donc son `TerminalWidget`, **avant**
d'émettre `layoutChanged` ; `GridWidget::rebuildPanes` détruit alors le `PaneWidget` orphelin, dont
le destructeur faisait `setParent(nullptr)` sur un widget déjà mort.

Le destructeur se gardait du cas inverse — la session survit au pane, cf. l'entrée du 2026-08-06 —
mais pas de celui-là. `QPointer` couvre les deux d'un coup : le pointeur s'annule seul à la
destruction du `QObject` visé, et le `if (terminalWidget_)` déjà présent suffit alors.
`displayedSession_` passe en `QPointer` pour la même raison. Vérifié sur 8 cycles.

### 2026-08-27 — Faire tourner l'app Linux sur le Mac, pour la recette visuelle

À ce stade L2 la cible ne dépend que de `Qt6::Widgets` — pas encore de QtDBus — `Pty.cpp` porte déjà
son `#if defined(__linux__)` et `ProcessDirectory` échoue silencieusement hors `/proc`. Donc
`brew install qt` puis `cmake --preset debug -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt` suffit à
compiler et lancer l'application sur macOS, ce qui rend la recette visuelle possible sans machine
Linux. Le rendu diffère (style Fusion contre Breeze), la structure non.

Deux pièges pour qui refait la manœuvre :

- **`QKeySequence("Ctrl+Shift+D")` devient ⌘⇧D sur macOS**, Qt traduisant `Ctrl` en Command. Tester
  les raccourcis « Ctrl+Maj » depuis un Mac demande `command down`, pas `control down` — sinon les
  touches partent au shell, ce qui ressemble à un raccourci mort.
- L'avertissement du 2026-08-06 sur `System Events` tient toujours, mais se précise : `keystroke`
  **ciblé sur le processus** (`tell (first process whose unix id is …)`) s'est révélé fiable, alors
  que `click at {x, y}` en coordonnées globales n'a jamais atteint la fenêtre sur un écran secondaire.

### 2026-08-27 — `termix_services` : le Qt qui n'est pas de l'interface

`ProcessRunner` et `ControlChannel` ont des suites jumelles côté macOS, mais ils ont besoin de
`QProcess` — or `termix_tests` ne liait que `termix_core`, resté volontairement sans Qt depuis L0.
Trois issues étaient possibles : renoncer aux suites jumelles (donc à la règle 7 pour tout ce qui
touche à un processus, et il y en aura encore en L4 et L5), apprendre Qt à `termix_core` (donc
perdre la garantie que les types purs de la règle 6 n'y touchent pas), ou séparer.

Retenu : une cible intermédiaire **`termix_services`**, qui lie `termix_core` et `Qt6::Core` et
que `termix_app` comme `termix_tests` consomment. Le découpage rend la règle 6 *structurelle* au
lieu d'être une consigne : un type pur qui inclurait Qt ne compilerait plus dans `termix_core`.
`termix_services` n'existe que sous `TERMIX_BUILD_APP`, et `tests/CMakeLists.txt` bascule alors sur
lui — il tire `termix_core` derrière lui, le relier aux deux ferait doublon au lien.

### 2026-08-27 — `HostStore` sans Qt, et `save` qui rend un booléen

Deux écarts par rapport à `HostStore.swift`, tous deux forcés par la même contrainte.

`HostStore` est une classe C++ ordinaire, pas un `QObject`, contrairement à `LayoutStore` et
`WorkspaceStore`. Ce n'est pas une incohérence gratuite : ces deux-là n'ont pas de suite jumelle
côté macOS, `HostStore` si. Il doit donc vivre dans `termix_core`. La notification de changement
passe par un `std::function<void()>`, ce que `@Observable` fait implicitement en Swift.

`save` rend un `bool` — « le maître de multiplexage doit être renouvelé » — là où la version macOS
envoie elle-même le `-O exit`. Sans acteur à attendre, et le magasin n'ouvrant aucun processus,
c'est la couche applicative qui agira. Écarté : un signal Qt, qui aurait ramené `QObject` et donc
le problème de départ.

**Écart connu, à traiter plus tard** : le tri se fait sur `std::string::operator<`, là où macOS
emploie `localizedStandardCompare` — donc « srv10 » avant « srv2 », et les capitales avant les
minuscules. `LayoutStore` et `WorkspaceStore` ont déjà ce défaut depuis L2. À corriger d'un coup,
avec un comparateur naturel partagé, plutôt que trois fois.

### 2026-08-27 — `ProcessRunner` : `QProcess` dispense des fichiers de travail

La version macOS passe par des fichiers temporaires plutôt que par des `Pipe`, parce qu'un tampon de
tube plein suspend le fils pendant qu'on attend sa mort. `QProcess` vide les tubes au fil de l'eau
depuis la boucle d'événements : le problème ne se pose pas, et l'erreur `scratchFileUnavailable`
n'a pas de jumelle ici. Le cas est quand même éprouvé (« Une grosse sortie ne bloque pas
l'exécution », 1,1 Mo par tubes) — c'est la régression qu'on ne veut pas réintroduire un jour en
changeant de mécanisme.

Le canal d'écriture est fermé **systématiquement**, entrée fournie ou non : sans quoi un `cat` sans
entrée hériterait de celle de l'application et attendrait indéfiniment.

Les suites Qt ont besoin d'une boucle d'événements que Catch2 ne fournit pas : un `QCoreApplication`
statique par exécutable de test, et un `QEventLoop` par appel qui joue le rôle du `await` des tests
Swift, avec un garde-fou de 30 s pour qu'un rappel jamais émis fasse échouer le test au lieu de
suspendre la suite.

### 2026-08-27 — `ControlChannelRunner.cpp`, et pourquoi le nom diverge

Le type pur `ControlEndpoint` occupe `ControlChannel.hpp` depuis L0 — le scinder aurait fait bouger
un en-tête que tout le monde inclut. L'acteur atterrit donc dans `ControlChannelRunner.hpp/.cpp`.
C'est la seule entorse à la règle « les noms de fichiers reprennent ceux de `macos/Termix/` », et
elle est locale.

Les rappels ne capturent **que l'endpoint**, jamais `this` : un `ControlChannel` détruit pendant
qu'un `ssh` tourne encore ne doit pas laisser un pointeur pendant derrière lui. C'est ce qui permet
au chaînage `run` → (code 255) → `probe` → « indisponible » de rester sûr sans compter sur la durée
de vie de l'appelant.

### 2026-08-28 — `GridController::start` ne prévenait personne

Découvert en branchant la sidebar : ouvrir une session SSH dans une cellule qui en avait déjà une
laissait le pane afficher du vide. `SessionManager::start` détruit la session précédente et la
remplace, mais `GridController::start` n'émettait aucun signal — `GridWidget` ne relayait donc
jamais, et `PaneWidget` gardait le terminal d'avant.

Le défaut existait depuis L2 sans se voir : le seul chemin qui appelait `start` était le bouton
« Nouveau shell local » du lanceur, qui enchaîne sur `controller_->focus(cellID_)` et provoquait le
relayout **par ricochet**. Le `QPointer` posé le 2026-08-27 a changé le symptôme, pas la cause : au
lieu d'un pointeur pendant, une case vide.

Corrigé par un signal `sessionsChanged` distinct de `layoutChanged`, parce que c'est ce qui se passe
vraiment : la grille n'a pas bougé, son contenu si. Écarté : réutiliser `layoutChanged`, qui aurait
marché mais aurait menti sur la nature du changement et fait recalculer des géométries pour rien.

### 2026-08-28 — Entrée liée explicitement dans la sidebar

`QTreeWidget::itemActivated` suit la convention d'activation de la plateforme, et celle-ci ne retient
pas toujours la touche Entrée — vérifié à l'écran : la sélection au clavier fonctionnait, Entrée ne
déclenchait rien. Deux `QShortcut` (`Key_Return` et `Key_Enter`, portée
`Qt::WidgetWithChildrenShortcut`) posent la liaison sans dépendre du style. Le double-clic continue
de passer par `itemActivated`.

Note de méthode pour la recette visuelle : `click at {x, y}` de `System Events` n'a **jamais** atteint
la fenêtre, ni sur écran secondaire ni sur l'écran principal. La navigation au clavier ciblée sur le
processus (`keystroke tab`, `key code 125`, `keystroke return`) marche de façon fiable. L'avertissement
du 2026-08-06 tenait donc à l'envers de ce qu'on croyait : c'est le clic simulé qui est inutilisable,
pas la frappe.

### 2026-08-28 — Recette L3 partielle : ce qui reste à éprouver sur une vraie machine

Vérifié ici : fiche → sidebar → `HostStore::target` → `SSHCommandBuilder` → `/usr/bin/ssh`, avec le
port de la fiche, sur un hôte à port fermé (`127.0.0.1:1`) qui répond « Connection refused » dans le
pane, dont l'en-tête prend le nom de l'hôte. `~/.termix/cm` créé en `0700`.

Non éprouvé, faute d'hôte SSH sous la main : le multiplexage réel (maître vivant, `-O check`
positif), le `kill -9` du `ssh` suivi de la reconnexion, et le réveil de veille. Ces trois-là
attendent `SleepWatcher` et la détection de sortie de toute façon.

### 2026-08-28 — Les gravités sont la seule chose que la palette ne sait pas dire

`QPalette` n'a pas de rôle pour « avertissement » ni « erreur » — et il en faut un pour les bandeaux
de pane comme pour le marquage production. C'est la première entorse au principe « Termix ne fixe
aucune couleur », et elle est cadrée : les teintes sont posées (`Theme::severityBase`) mais
**choisies selon la clarté du thème** — un rouge sombre sur fond sombre ne se lit pas, un rouge clair
sur fond clair non plus — puis mélangées au fond de la fenêtre pour rester à sa clarté au lieu de
trancher. Les textes et les icônes autour continuent de venir de la palette.

Le marquage production l'emporte sur le focus : la bordure rouge est là en permanence, à 2 px, c'est
tout son intérêt. L'en-tête ne prend donc pas la paire `Highlight`/`HighlightedText` d'un pane
actif ; seule l'intensité du rouge change selon le focus.

### 2026-08-28 — `SleepWatcher` : écrit, pas éprouvé

`QDBusConnection::systemBus()` + `PrepareForSleep` sur `org.freedesktop.login1`. Le signal porte un
booléen : `true` annonce l'endormissement, `false` le réveil — seul le second nous intéresse, c'est
là que le réseau revient. Bus absent = `isAvailable()` faux et repli silencieux, le backoff prend le
relais plus lentement.

**Non vérifié à l'exécution** : la machine de développement est un Mac, sans logind ni bus système.
Qt6::DBus compile et se lie, la construction ne plante pas, le repli s'active — c'est tout ce qui a
pu être constaté. À reprendre dans la recette L3 sur une vraie machine Linux, avec
`systemctl suspend`.

### 2026-08-28 — Recette de la reconnexion, éprouvée sur un port fermé

Un hôte pointant sur `127.0.0.1:1` fait échouer `ssh` en quelques millisecondes, ce qui rend le cycle
complet observable en une trentaine de secondes au lieu d'attendre des expirations réseau : six
tentatives, backoff visible dans le bandeau (« Nouvelle tentative dans 4 s »), puis « reste
injoignable après 5 tentatives » en rouge avec le bouton « Reconnecter ». Aucune boucle infinie.
C'est le montage à réutiliser pour éprouver cette partie sans hôte SSH sous la main.

### 2026-08-28 — Trois callbacks pour interroger le même objet : `HostStore` passe en direct

`GridController` avait accumulé un `HostResolver`, puis un `ProductionCheck`, et il allait lui en
falloir un troisième pour remplir les menus d'hôtes. Trois indirections pour poser trois questions à
`HostStore` : l'abstraction ne protégeait rien, elle dupliquait juste l'accès.

Remplacées par un `HostStore*` posé par la fenêtre. Le sens de la dépendance reste correct —
`app/` vers `ssh/`, du haut vers le bas — et `PaneWidget` peut enfin construire ses propres menus
sans qu'on lui fasse passer une fermeture de plus. Trois membres et une trentaine de lignes en
moins.

### 2026-08-28 — `ui/HostMenu`, partagé entre trois surfaces

Le même menu sert au lanceur d'un pane vide (« Se connecter à… »), au pane orphelin
(« Réassigner à… ») et, à terme, à la palette de commandes. Plat tant qu'aucune catégorie n'existe,
en sous-menus dès qu'il y en a une, les hôtes sans catégorie en dernier après un séparateur —
exactement le `hostMenuContent` de `TerminalPaneView.swift`.

Le pane orphelin dit ce qui manque au lieu de se replier discrètement sur un shell local : « Hôte
introuvable », puis le choix entre réassigner et abandonner. Ni crash, ni suppression silencieuse.

### 2026-08-28 — Les libellés standard de Qt ne sont pas traduits par magie

Le dialogue de réglages affichait « Close ». `QDialogButtonBox::Close` et les boutons standard de
`QMessageBox` viennent des traductions de Qt lui-même, pas des nôtres. Deux mesures, pas une :

- `main.cpp` charge `qtbase_<locale>.qm` depuis `QLibraryInfo::TranslationsPath` — ce qui corrige
  aussi les menus contextuels natifs des champs de saisie. Absent (paquet `qt6-translations` non
  installé), l'app reste utilisable, en anglais sur ces boutons-là seulement.
- Nos propres boutons sont nommés en clair (`addButton("Fermer", …)`) plutôt que pris dans
  l'énumération standard. C'est la partie qui ne dépend de rien.

À surveiller au moment de l'empaquetage : ajouter `qt6-translations` aux dépendances recommandées.

### 2026-08-28 — Menu contextuel de la sidebar complété, et ce qui n'a pas pu être vérifié

Aligné sur `SidebarView.swift` : « Ouvrir dans ce pane » / « Ouvrir dans un nouveau pane » (qui
scinde d'abord, comme `openHostInNewPane`), et « Tester le canal de contrôle », qui lance un
`uname -sr; uptime` par `ControlChannel` et rend la réponse — ou l'explication de son absence.
« Explorer les fichiers… » et « Tâches planifiées… » restent pour L4 et L5.

**Limite de la recette, à assumer** : le menu contextuel lui-même n'a pas pu être ouvert à l'écran
sur cette machine. `click at {x, y}` de `System Events` n'atteint pas la fenêtre (voir l'entrée du
2026-08-28 sur la méthode) et Shift+F10 n'est pas une convention macOS. Ce qui est vérifié, ce sont
les chemins que ces entrées appellent, pris séparément : `connectHost` à l'écran, `GridEngine::split`
et `ControlChannel::run` par leurs suites, `setCategory`/`setProduction`/`remove` par
`HostStoreTests`. Le câblage du menu, lui, sera confirmé au premier clic sur une vraie machine.

### 2026-08-28 — `NaturalOrder` : la dette de tri soldée aux trois endroits

Signalée le 2026-08-27 : les magasins triaient sur `std::string::operator<`, donc « srv10 » avant
« srv2 » et les capitales avant les minuscules, là où macOS emploie `localizedStandardCompare`.
`support/NaturalOrder` rend les trois propriétés qui comptent — casse ignorée, accents repliés,
chiffres lus comme des nombres — et sert à `HostStore` (hôtes **et** catégories) comme à
`WorkspaceStore`. `LayoutStore` ne trie ni ici ni là-bas : il garde l'ordre d'insertion, la parité
est déjà bonne.

**Le contrat est en deux temps**, et c'est ce que la première écriture des tests avait raté : la
comparaison principale ignore casse et accents, puis les octets bruts départagent ce qu'elle laisse
à égalité. Sans ce second temps l'ordre ne serait pas total et `std::ranges::sort` rendrait un
résultat dépendant de l'ordre d'entrée — ce qui, pour une liste rechargée depuis un JSON, veut dire
un affichage qui bouge sans raison. Les premiers tests demandaient simultanément
`compare("Acme", "acme") == 0` et « l'ordre est total » : contradictoire. C'est la suite qui était
fausse, pas le code.

Pas de jumelle Swift : `localizedStandardCompare` vient de Foundation, il n'y a rien à éprouver
d'une fonction du système. Première suite Linux sans miroir — l'écart est voulu et se lit en tête du
fichier.

Limite assumée : le repli d'accents couvre le supplément Latin-1, pas l'Unicode entier. Une vraie
collation demanderait ICU ou `QCollator`, or ces magasins doivent rester sans Qt pour que
`termix_tests` les atteigne.

### 2026-08-28 — Éprouver le SFTP sans serveur : `sftp-server` en direct

`SFTPWireTests` couvre l'encodage des trames, pas le dialogue. Et monter un serveur SSH pour tester
le transport aurait été disproportionné — sans compter qu'il faudrait le refaire sur chaque machine
de développement et en CI.

`sftp-server` d'OpenSSH parle **exactement** le protocole qui circule derrière `ssh -s hôte sftp` :
c'est le même binaire, à l'autre bout. Le lancer en local, sur stdin/stdout, éprouve donc le
transport entier — négociation de version, réassemblage du flux, pagination des `READDIR`,
découpage en morceaux de 32 Kio, statuts d'erreur — sans réseau, sans authentification et sans rien
à installer.

D'où un **second constructeur** qui prend un exécutable et ses arguments au lieu d'un
`ControlEndpoint`. Ce n'est pas une couture creusée pour les tests : c'est la reconnaissance que le
transport ne dépend pas de `ssh`, seulement d'un couple de tuyaux qui parle SFTP v3. La suite se
saute d'elle-même quand le binaire est introuvable, et connaît les quatre emplacements habituels
(macOS/Fedora, Debian/Ubuntu, Arch, ancienne Fedora).

Ce que ça a rapporté tout de suite : la boucle de pagination (300 fichiers, plusieurs `READDIR`) et
le découpage (100 Kio, quatre morceaux) sont vérifiés contre un vrai serveur, pas contre une idée de
ce qu'un serveur ferait.

### 2026-08-28 — Une chaîne de rappels ne doit jamais se détruire elle-même

`SFTPService` enchaîne des allers-retours là où Swift écrit un `while` dans une fonction `async` :
ouvrir, boucler sur les morceaux, fermer. L'état de la boucle vit dans un `shared_ptr<function>` que
la chaîne se passe, et la première écriture cassait le cycle en faisant `*next = nullptr` depuis
l'intérieur du corps de `next`. Segfault immédiat, trouvé par la suite : détruire la fermeture
pendant qu'elle s'exécute emporte ses captures, et les lignes suivantes lisent de la mémoire morte
(`this == nullptr` dans `SFTPTransport::request`).

Deuxième tentative, fausse aussi : l'étape capture un `weak_ptr` et plus personne ne tient la
chaîne entre deux allers-retours — elle meurt avec la portée d'appel et la boucle s'arrête *sans
rien dire*, ce qui est pire qu'un plantage.

La forme juste tient en deux règles :

- l'étape ne se retient **jamais** elle-même : elle capture un `weak_ptr` ;
- **le rappel en attente chez le transport la retient**, en capturant le `shared_ptr` verrouillé au
  début du corps. Il vit dans le `pending_` du transport, donc exactement le temps qu'il faut, et
  la chaîne se libère d'elle-même quand le dernier rappel meurt.

Même correction appliquée à `SFTPTransport::listDirectory`, qui avait le même défaut.

### 2026-08-28 — Ce que la suite a corrigé dans mes attentes, pas dans le code

Deux fois de suite, l'échec venait du test. Le listage range les dossiers d'abord **puis** les
fichiers dans l'ordre naturel : `.caché` est un fichier, il se range donc avec eux et non en tête,
contrairement à ce que la première écriture attendait. C'est le second cas de la session après
`NaturalOrder` — les tests écrits d'après une intuition de l'ordre attendu, plutôt que d'après la
règle énoncée, se trompent dans le même sens.

### 2026-08-28 — La VM OrbStack, et ce que la première compilation Linux a trouvé

Tout le port avait été écrit et éprouvé sur un Mac, avec Qt de Homebrew et libc++. La première
compilation sur une vraie machine Linux (Ubuntu 25.10, GCC 15, Qt 6.9.2, dans une VM OrbStack) a
échoué **immédiatement** : `terminal/XtermPalette.cpp` employait `size_t` et `uint8_t` nus. libc++
les tire par transitivité, libstdc++ non. Le fichier date de L1 et personne ne l'avait vu — il
n'était pas dans le chemin de compilation de la CI au moment où elle est passée.

Deux avertissements `-Wformat-truncation` de GCC ensuite, sur `Iso8601.cpp` et
`CronExpressionTests.cpp` : le compilateur ne sait pas borner `tm_year`, donc un tampon de 32 octets
lui paraît juste. Passés à 64 — le coût est nul et la compilation redevient silencieuse, ce qui est
la seule façon de garder les avertissements utiles.

Leçon : **compiler sur les deux plateformes est un test à part entière**. Le partage de fichiers
d'OrbStack n'ayant pas exposé le dossier du Mac, les sources sont recopiées dans la VM par `rsync`
via `~/OrbStack/ubuntu/home/arthur/` ; le dossier de compilation reste côté VM.

### 2026-08-28 — La thèse du projet, enfin éprouvée pour de vrai

`SSHIntegrationTests.cpp` monte un maître de multiplexage **avec les options de Termix**
(`SSHCommandBuilder::multiplexingOptions`, pas des options inventées pour le test) vers un `sshd`
local, puis vérifie ce que le projet promet depuis le premier jour :

- le canal de contrôle trouve le maître (`-O check` positif) ;
- une commande y passe et rend la sortie du serveur ;
- **le SFTP se greffe sur cette connexion** et liste `/` ;
- un aller-retour de 70 Kio traverse le multiplexage ;
- **sans maître vivant, le canal *et* le SFTP refusent** au lieu d'ouvrir une connexion neuve.

Ce dernier point est la règle non négociable — une connexion de secours rejouerait la 2FA ou ferait
clignoter une clé FIDO sur un simple clic. Elle était jusqu'ici garantie par le
`ProxyCommand=/usr/bin/false` de `controlEndpoint` et par les tests de `ControlChannel`, qui ne
prouvaient que l'échec, jamais le succès symétrique. Les deux sont maintenant vérifiés côte à côte.

La CI installe `openssh-server` et monte un `ssh localhost` sans mot de passe : ces suites y tournent
au lieu de s'y sauter. La recette de L3 et L4 devient un invariant vérifié à chaque commit plutôt
qu'une note dans ce journal.

### 2026-08-28 — `SleepWatcher` déplacé dans `support/`

Il était dans `app/`, donc dans `termix_app`, donc hors de portée de `termix_tests`. Or c'est du Qt
sans interface : sa place est dans `termix_services`, comme `ProcessRunner` et `ControlChannel`. Le
test qui en découle vérifie le **branchement** — sur une machine avec logind la connexion au signal
doit réussir, ailleurs le repli doit être silencieux. La réception d'un vrai `PrepareForSleep`
demande une suspension réelle et reste hors de portée d'une suite automatique.

### 2026-08-28 — `RemoteEditSession` : réarmer la surveillance, et pourquoi

`QFileSystemWatcher` cesse de suivre un chemin dès que le fichier disparaît — et un éditeur qui
enregistre « proprement » (vim avec `backupcopy=no`, VS Code) n'écrit pas dans le fichier : il écrit
à côté et renomme par-dessus. Sans réarmement après chaque événement, la deuxième sauvegarde passe
inaperçue. C'est exactement le piège que la version macOS contourne en se réarmant sur `.delete` et
`.rename`, avec un mécanisme différent et la même cause.

Le conflit se détecte sur la **signature** que le serveur annonçait au téléchargement — taille et
date de modification. Toute différence avant écriture veut dire que quelqu'un d'autre a écrit
entre-temps, et les trois issues sont éprouvées séparément : écraser, reprendre la version du
serveur, déposer une copie `.termix-<horodatage>` à côté sans rien toucher.

**Un écart délibéré avec macOS** : `saveAsCopy` passe par `Uploading` avant `Saved`. La version Swift
reste en « conflit » pendant l'envoi, ce qui ment sur un gros fichier — les deux autres issues
affichent l'envoi, celle-là n'avait pas de raison de s'en dispenser.

Les copies locales vivent dans `$XDG_CACHE_HOME/termix/remote-edit/<hôte>/<condensé>/<nom>`, et
`Paths::cacheDirectory()` est **séparé** du dossier de configuration. C'est délibéré et ça nuance la
note en tête de `Paths.hpp` : le dossier de configuration se copie d'une machine à l'autre, un cache
non. Un dossier par fichier distant, avec le nom d'origine conservé — deux `config.yml` de deux
serveurs ne doivent pas se recouvrir, et l'éditeur a besoin de l'extension pour colorer la syntaxe.

### 2026-08-28 — `TransferQueue` : une annulation n'est pas une panne

Le point qui méritait un test : quand on annule, le travail en cours finit par rendre une erreur
« envoi annulé ». La laisser écrire l'état ferait apparaître un abandon volontaire comme un
incident. La file fige donc l'état à `Cancelled` et ignore ce que le travail rapporte ensuite.

L'avancement d'ensemble ne compte que ce qui tourne : sinon l'indicateur reculerait à chaque
nouveau transfert ajouté à une file déjà pleine de succès.

### 2026-08-28 — `QProcess` avant `QCoreApplication` : le rappel qui n'arrive jamais

`FileBrowserModelTests` a échoué d'une façon déroutante : **un seul** cas en échec sur sept, et le
même cas passait quand on le lançait seul... pendant que d'autres, lancés seuls, échouaient à leur
tour. Le point commun : c'était toujours le **premier** cas exécuté par le binaire.

La cause n'est pas dans le modèle. Ces tests lancent une opération SFTP — donc un `QProcess` — avant
d'entrer dans la boucle d'attente, alors que les suites précédentes n'en créaient un qu'à l'intérieur
de `waitFor`, après que celui-ci ait réclamé le `QCoreApplication` statique. Sans instance
d'application, le processus **démarre** mais ses notifications de lecture ne sont jamais armées :
`isLoading` reste vrai, aucune erreur n'est levée, et l'attente expire en silence.

Corrigé dans le harnais — `application()` est désormais la première chose que fait
`REQUIRE_SFTP_SERVER()`, dans les quatre suites qui l'emploient, y compris celles qui n'en avaient
pas besoin aujourd'hui. La règle vaut d'être retenue : **toute suite qui touche à `QProcess` doit
s'assurer que `QCoreApplication` existe d'abord**, et l'ordre d'exécution ne doit pas décider du
résultat.

### 2026-08-28 — `FileBrowserModel` : la moitié testable du navigateur

Navigation distante avec retour en arrière sur un dossier illisible — un lien symbolique vers un
fichier, ou un dossier sans droit de lecture, ramène au précédent plutôt que de laisser le volet vide
sans explication. Volet local trié comme le distant (dossiers d'abord, puis `NaturalOrder`).
Transferts par la file, dans les deux sens, fichiers et dossiers.

Le rafraîchissement des deux volets attend que la file **se vide**, et non chaque fichier : déposer
trente fichiers ne doit pas relister le dossier trente fois. Un seul minuteur à la fois, d'où le
drapeau `refreshPending_`.

### 2026-08-28 — L3 avait été déclaré terminé avec une sidebar amputée

Signalé par Arthur en comparant avec macOS : `SidebarView.swift` a **cinq** sections — Workspaces,
Hôtes, Snippets, Dispositions, Problèmes — et la version Linux n'en avait qu'une. L'entrée du
2026-08-06 disait pourtant que la vraie sidebar viendrait en L3 et « remplacera probablement ces
dialogues plutôt que de coexister avec eux », en parlant des deux dialogues du menu Fichier sortis
en L2. Ni la lecture du plan ni celle du journal n'ont suffi : c'est la comparaison fichier à
fichier qui a montré le trou.

Corrigé : quatre sections sur cinq (Snippets appartient à L5, avec son magasin), repliables, l'état
de repli persisté dans `collapsedSidebarSections` de `preferences.json` — le même champ, avec les
mêmes identifiants `hosts:<catégorie>` que macOS, donc un dossier de configuration copié d'une
machine à l'autre retrouve ses sections dans le même état. La recherche filtre **toutes** les
sections et les ouvre toutes pendant qu'elle est active : un résultat caché dans une section repliée
n'existe pas pour l'utilisateur.

Les deux dialogues « Ouvrir une disposition… / un workspace… » du menu Fichier sont supprimés, comme
prévu. Un workspace qui référence un hôte disparu se signale dans la liste avant d'être ouvert,
plutôt qu'après.

`PreferencesStore` est monté en avance sur L5 pour ça : seul le repli des sections y est branché,
les règles de `DangerGuard` et l'apparence du terminal attendent leur jalon.

**Leçon de méthode** : cocher un jalon sur la foi de sa liste dans le plan ne suffit pas. La liste
de L3 disait « `HostStore` + éditeur de fiche » sans détailler les sections, et le reste du travail
avait l'air complet. Une comparaison mécanique des fichiers macOS sans équivalent Linux aurait
attrapé ça tout de suite — elle est désormais dans la recette de parité.

### 2026-09-08 — Alt comme Meta, réglable, en même temps que macOS

Suit la fonction née côté macOS le même jour (voir `progress.md`) : `optionAsMeta` dans
`preferences.json`, optionnel, `true` à l'absence. Porté d'emblée plutôt que laissé au rattrapage,
parce que le champ voyage : un dossier de configuration copié d'un Mac ici, puis renvoyé, aurait
perdu le réglage au premier `persist()` de la version qui l'ignore — `from_json` ne conserve pas les
clés inconnues.

`TerminalWidget` ne pose plus `VTERM_MOD_ALT` quand le réglage est faux, aux deux endroits qui le
posaient : le modificateur des touches nommées et celui du texte. `SessionManager::setOptionAsMeta`
l'applique aux sessions ouvertes et le retient pour les suivantes ; `MainWindow` le passe à chaque
onglet créé et relaie le signal du dialogue à tous les onglets déjà ouverts.

`PreferencesDialog` gagne son onglet « Clavier » et reçoit désormais le `PreferencesStore` — les
règles de `DangerGuard` l'y rejoindront en L5. `tests/PreferencesStoreTests.cpp` est nouveau, avec
les deux cas jumeaux de la suite Swift.
