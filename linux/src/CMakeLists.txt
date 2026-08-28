include(FetchContent)

FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
)
FetchContent_MakeAvailable(nlohmann_json)

# Types purs et persistance. Aucune dépendance d'interface — voir la règle 6 du CLAUDE.md racine.
add_library(termix_core
    app/Workspace.cpp
    cron/CronExpression.cpp
    cron/CronHistoryStore.cpp
    cron/CrontabDocument.cpp
    grid/GridEngine.cpp
    grid/GridGeometry.cpp
    grid/GridLayout.cpp
    sftp/SFTPWire.cpp
    snippets/Snippet.cpp
    snippets/SnippetTemplate.cpp
    ssh/ControlChannel.cpp
    ssh/ControlSocket.cpp
    ssh/HostStore.cpp
    ssh/SSHCommandBuilder.cpp
    ssh/ShellIntegration.cpp
    ssh/TermixHost.cpp
    support/Base64.cpp
    support/ConfigArchive.cpp
    support/FuzzyMatch.cpp
    support/Iso8601.cpp
    support/JsonStore.cpp
    support/NaturalOrder.cpp
    support/Paths.cpp
    support/PreferencesStore.cpp
    support/Result.cpp
    support/Sha256.cpp
    support/Uuid.cpp
    terminal/DangerGuard.cpp
    terminal/Osc7Parser.cpp
    terminal/ProcessDirectory.cpp
    terminal/TypedLine.cpp
    terminal/XtermPalette.cpp
)

target_include_directories(termix_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(termix_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(termix_core PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
)

# L'application elle-même : seule cette cible connaît Qt et libvterm. `termix_core` reste
# compilable et testable sans les deux (voir le journal du 2026-08-05).
if(TERMIX_BUILD_APP)
    find_package(Qt6 REQUIRED COMPONENTS DBus Widgets)

    set(CMAKE_AUTOMOC ON)

    # Le Qt qui n'est pas de l'interface : processus, canal de contrôle, veille. Cible à part pour
    # que `termix_tests` l'atteigne — `termix_core` ne doit pas apprendre Qt pour autant, et une
    # bibliothèque intermédiaire fait respecter la règle mieux qu'un commentaire.
    add_library(termix_services
        sftp/FileBrowserModel.cpp
        sftp/RemoteEditSession.cpp
        sftp/SFTPService.cpp
        sftp/SFTPTransport.cpp
        sftp/TransferQueue.cpp
        ssh/ControlChannelRunner.cpp
        support/ProcessRunner.cpp
        support/SleepWatcher.cpp
    )
    target_link_libraries(termix_services PUBLIC termix_core Qt6::Core Qt6::DBus)
    target_compile_options(termix_services PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
    )

    add_executable(termix_app
        app/GridController.cpp
        app/GridDividerWidget.cpp
        app/GridWidget.cpp
        app/LayoutStore.cpp
        app/LayoutThumbnail.cpp
        app/main.cpp
        app/MainWindow.cpp
        app/PaneWidget.cpp
        app/SessionManager.cpp
        app/WorkspaceStore.cpp
        sftp/FileBrowserWidget.cpp
        terminal/PaneNotices.cpp
        terminal/Pty.cpp
        terminal/Scrollback.cpp
        terminal/TerminalSession.cpp
        terminal/TerminalWidget.cpp
        terminal/VTermBridge.cpp
        ui/HostEditor.cpp
        ui/HostMenu.cpp
        ui/IconButton.cpp
        ui/PreferencesDialog.cpp
        ui/ShellIntegrationDialog.cpp
        ui/SidebarWidget.cpp
        ui/Theme.cpp
    )
    set_target_properties(termix_app PROPERTIES OUTPUT_NAME termix)

    # `termix_services` tire `termix_core` derrière lui : le relier ici aussi ferait doublon.
    target_link_libraries(termix_app PRIVATE termix_services vterm Qt6::DBus Qt6::Widgets)
    target_compile_definitions(termix_app PRIVATE TERMIX_VERSION="${PROJECT_VERSION}")
    target_compile_options(termix_app PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
    )
endif()
