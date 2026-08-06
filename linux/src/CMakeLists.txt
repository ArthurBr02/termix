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
    ssh/SSHCommandBuilder.cpp
    ssh/ShellIntegration.cpp
    ssh/TermixHost.cpp
    support/Base64.cpp
    support/ConfigArchive.cpp
    support/FuzzyMatch.cpp
    support/Iso8601.cpp
    support/JsonStore.cpp
    support/Paths.cpp
    support/PreferencesStore.cpp
    support/Result.cpp
    support/Sha256.cpp
    support/Uuid.cpp
    terminal/DangerGuard.cpp
    terminal/Osc7Parser.cpp
    terminal/TypedLine.cpp
)

target_include_directories(termix_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(termix_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(termix_core PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
)
