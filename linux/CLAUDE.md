# Termix — Linux

Port C++/Qt6 de la version macOS. Les règles communes aux deux plateformes sont dans le `CLAUDE.md`
de la racine ; ce fichier ne couvre que ce qui est propre à Linux.

**Le plan de port est `specs/PLAN_LINUX.md`** — il contient la table de correspondance macOS→Linux
et les jalons L0 à L5. `specs/progress-linux.md` se met à jour en fin de chaque tâche.

## Stack

- **C++20**, CMake ≥ 3.24, GCC 12+ ou Clang 15+.
- **Qt6 (QtWidgets)** pris dans la distribution : `Qt6::Widgets`, `Qt6::DBus`.
- **libvterm** (MIT) vendored dans `third_party/` — automate VT seul, le rendu est à nous.
- **nlohmann/json** pour la persistance, **Catch2 v3** pour les tests, tous deux par `FetchContent`.

Pas de SwiftTerm ni d'équivalent : `TerminalWidget` dessine lui-même l'écran que libvterm tient.

## Commandes

Depuis `linux/` :

```sh
cmake --preset debug && cmake --build --preset debug
ctest --preset debug --output-on-failure
ctest --preset debug -R GridEngine        # une seule suite
./build/debug/src/termix
```

Dépendances de compilation, sur Debian/Ubuntu :

```sh
apt install build-essential cmake ninja-build qt6-base-dev libgl1-mesa-dev
# Facultatif : `openssh-server` fait tourner les suites d'intégration au lieu de les sauter.
```

## Organisation du code

```
linux/
  third_party/libvterm/
  src/
    app/        main, Application, AppState, MainWindow (QTabBar), Actions, SleepWatcher
    grid/       GridEngine, GridGeometry, GridLayout, GridWidget, GridDivider,
                LayoutThumbnail, LayoutStore
    terminal/   Pty, VTermBridge, TerminalWidget, TerminalSession, SessionManager,
                Scrollback, ProcessDirectory, Osc7Parser, InputBroadcaster, TypedLine,
                DangerGuard, PaneNotices
    ssh/        TermixHost, SshCommandBuilder, HostStore, ControlChannel, ControlSocket,
                ShellIntegration
    sftp/       SftpWire, SftpTransport, SftpService, FileBrowserWidget, FileBrowserModel,
                TransferQueue, RemoteEditSession
    snippets/   Snippet, SnippetTemplate, SnippetStore
    cron/       CronExpression, CrontabDocument, CronService, CronHistoryStore,
                SchedulerModel, SchedulerWidget, EntryEditor
    ui/         RootWidget, SidebarWidget, CommandPalette, HostEditor, SnippetEditor,
                PreferencesDialog, ConfirmationDialogs, DropDestinationDialog
    support/    JsonStore, Paths, PreferencesStore, ProcessRunner, FuzzyMatch, Logger
  tests/        un fichier par suite Swift, mêmes noms de cas
```

Les noms de fichiers reprennent ceux de `macos/Termix/` pour que la correspondance soit mécanique.
Namespace `termix::`. Les types purs (règle 6 de la racine) n'incluent **rien de Qt**.

## Conventions propres au C++

- **Concurrence** : une seule boucle d'événements, celle de Qt. **Aucun thread worker, aucun second
  runtime.** `QProcess` remplace `Process`, `QSocketNotifier` remplace `DispatchIO`, les
  signaux/slots remplacent les continuations `async/await`. C'est le modèle que le code Swift imite
  déjà — tout y revient au `MainActor`.
- **Erreurs** : les `enum Error` typés de Swift deviennent des `struct` portant un
  `std::string message() const` présentable, retournés dans `Result<T, E>` (`support/Result.hpp`,
  `std::expected` n'existant pas en C++20). **Pas d'exceptions dans les types purs.**
- **Tests** : Catch2 v3, un `TEST_CASE` par test Swift, même nom de cas.

## Pièges Linux

- **Les OSC arbitraires de libvterm** passent par `VTermStateFallbacks`, pas par les callbacks
  standards. Sans ce branchement, pas d'OSC 7, donc pas de cwd distant.
- **Ctrl+C, Ctrl+D, Ctrl+Z, Ctrl+L partent toujours au processus** et ne sont jamais capturés par
  l'application. Tous les raccourcis de l'app sont en `Ctrl+Maj`, transposition du `⌘` macOS.
- **`sun_path` fait 108 octets** sur Linux (104 sur macOS) : la constante de `ControlSocket` est par
  plateforme, mais le repli `/tmp` reste nécessaire.
- **Le cwd local** se lit par `readlink("/proc/<pid>/cwd")`, pas par une intégration shell.
- **Le réveil de veille** arrive par QtDBus, signal `PrepareForSleep(false)` de
  `org.freedesktop.login1.Manager` sur le bus système. Absence de bus = repli silencieux, le backoff
  de reconnexion prend le relais.
- **Repeindre le terminal** se fait sur les damage rects que libvterm fournit, jamais l'écran
  entier : c'est ce qui fait tenir 8 panes en sortie continue.
