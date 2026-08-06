cmake_minimum_required(VERSION 3.24)

project(termix
    VERSION 0.1.0
    DESCRIPTION "Plusieurs terminaux dans une grille malléable, hôtes SSH, SFTP"
    LANGUAGES CXX C
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "" FORCE)
endif()

option(TERMIX_BUILD_TESTS "Compiler la suite de tests" ON)
option(TERMIX_BUILD_APP "Compiler l'application Qt (nécessite Qt6::Widgets)" ON)

if(TERMIX_BUILD_APP)
    add_subdirectory(third_party/libvterm)
endif()

# `termix_core` n'a aucune dépendance d'interface : c'est ce qui permet de le compiler et de
# l'éprouver n'importe où, y compris sur le Mac qui porte l'autre implémentation. Qt n'entre en
# jeu que dans `termix_app`, plus loin dans ce même dossier `src/`.
add_subdirectory(src)

if(TERMIX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
