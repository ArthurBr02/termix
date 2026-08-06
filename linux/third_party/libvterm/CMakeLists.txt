# Bibliothèque C vendored (voir VENDORED.md) — pas de CMakeLists.txt en amont, celui-ci est nôtre.
add_library(vterm STATIC
    src/encoding.c
    src/keyboard.c
    src/mouse.c
    src/parser.c
    src/pen.c
    src/screen.c
    src/state.c
    src/unicode.c
    src/vterm.c
)

target_include_directories(vterm
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(vterm PRIVATE c_std_99)
target_compile_options(vterm PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Wall;-Wno-unused-parameter>
)
