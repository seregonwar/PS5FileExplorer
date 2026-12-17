cmake_minimum_required(VERSION 3.20)

# On Windows the full build (ShellUI module + launcher + RnpsDump) is done with
# build.ps1. This CMake target builds the ShellUI module only.

project(PS5FileExplorer CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(PFE_SOURCES
    src/main.cpp
    src/logging.cpp
    src/paths.cpp
    src/resources.cpp
    src/debug_settings_xml.cpp
    src/explorer_pages.cpp
    src/ipc.cpp
    src/mono_api.cpp
    src/navigation.cpp
    src/hooks.cpp
    src/rnps_patch.cpp
    src/rnps_hook.cpp
    src/elf_symbols.cpp
    third_party/onion_detour/source/detour.cpp
    third_party/onion_detour/source/hde64.cpp
    third_party/onion_detour/source/x64_relocator.cpp
    third_party/onion_detour/source/hotpatch.cpp
    third_party/onion_detour/source/trampoline_arena.cpp
)

add_executable(PS5FileExplorerShellUI ${PFE_SOURCES})
set_target_properties(PS5FileExplorerShellUI PROPERTIES OUTPUT_NAME "PS5FileExplorerShellUI.elf")

target_include_directories(PS5FileExplorerShellUI PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onion_detour/include"
)

target_compile_options(PS5FileExplorerShellUI PRIVATE
    -O2
    -fPIC
    -fPIE
    -fno-stack-protector
    -fno-plt
    -femulated-tls
    -frtti
    -fexceptions
    -Wall
    -Wextra
    -Wno-unused-parameter
)

target_link_libraries(PS5FileExplorerShellUI PRIVATE kernel_sys)
target_link_options(PS5FileExplorerShellUI PRIVATE -Wl,--gc-sections)

