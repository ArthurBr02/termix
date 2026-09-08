include(FetchContent)

FetchContent_Declare(Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.15.3.tar.gz
    URL_HASH SHA256=b0299ae552918220a7a6e21e7de5b714777f4e8c883fb70c4bb23fe01df8c6e3
)
FetchContent_MakeAvailable(Catch2)

# Un fichier par suite Swift, mêmes noms de cas : c'est le contrat de parité entre les deux
# implémentations (règle 7 du CLAUDE.md racine).
add_executable(termix_tests
    ConfigArchiveTests.cpp
    ControlSocketTests.cpp
    CronExpressionTests.cpp
    CrontabDocumentTests.cpp
    DangerGuardTests.cpp
    GridEngineTests.cpp
    GridGeometryTests.cpp
    HostStoreTests.cpp
    Iso8601Tests.cpp
    JsonStoreTests.cpp
    NaturalOrderTests.cpp
    Osc7ParserTests.cpp
    PathsTests.cpp
    PreferencesStoreTests.cpp
    ProcessDirectoryTests.cpp
    ResultTests.cpp
    SFTPWireTests.cpp
    SSHCommandBuilderTests.cpp
    ShellIntegrationTests.cpp
    SnippetTemplateTests.cpp
    TermixHostTests.cpp
    TypedLineTests.cpp
    UuidTests.cpp
    WorkspaceTests.cpp
    XtermPaletteTests.cpp
)

# Les suites des types Qt-mais-pas-UI (`ProcessRunner`, `ControlChannel`) n'existent que si
# l'application est compilée : c'est elle qui apporte Qt. `termix_services` tire `termix_core`
# derrière lui, d'où le `else` plutôt qu'un lien systématique aux deux.
if(TERMIX_BUILD_APP)
    target_sources(termix_tests PRIVATE ControlChannelTests.cpp FileBrowserModelTests.cpp
                                          ProcessRunnerTests.cpp
                                          RemoteEditSessionTests.cpp SFTPServiceTests.cpp SFTPTransportTests.cpp
                                          SleepWatcherTests.cpp
                                          SSHIntegrationTests.cpp
                                          TransferQueueTests.cpp)
    target_link_libraries(termix_tests PRIVATE termix_services Catch2::Catch2WithMain)
else()
    target_link_libraries(termix_tests PRIVATE termix_core Catch2::Catch2WithMain)
endif()
target_compile_options(termix_tests PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(termix_tests)
