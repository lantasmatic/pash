# Third-party dependencies (ARCHITECTURE.md §13).
#
# Everything here is static and position independent, or header-only, and is
# never installed: vendored subprojects are added with EXCLUDE_FROM_ALL, which
# also leaves their install() rules out of PassBash's install.

# Directory-scoped: vendored libraries are always static. Never set this globally
# (ARCHITECTURE.md §9.1).
set(BUILD_SHARED_LIBS OFF)

# ---------- tinyxml2 (vault payload codec, used privately by core)
set(tinyxml2_BUILD_TESTING OFF)
set(tinyxml2_SHARED_LIBS OFF)
add_subdirectory(tinyxml2 EXCLUDE_FROM_ALL)

# ---------- cloader (plugin loading, linked only into the executable)
set(CLOADER_BUILD_TESTS OFF)
set(CLOADER_BUILD_EXAMPLES OFF)
set(CLOADER_BUILD_DOCS OFF)
set(CLOADER_BUILD_COVERAGE OFF)
# Workaround: as a subproject, cloader would otherwise force CMAKE_INSTALL_PREFIX to
# vendors/cloader/install (ARCHITECTURE.md §14, risk 3). Shadowing the variable in
# this directory scope keeps PassBash's install prefix intact.
set(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT OFF)
add_subdirectory(cloader EXCLUDE_FROM_ALL)
# cloader puts its archive into <build>/lib, which is part of the staged tree in the fhs layout.
set_target_properties(cloader PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${PASH_OUTPUT_ARCHIVEDIR}$<0:>")

# Plugins and the SDK only need the header-only cloader::Loadable and the factory
# macros. They must not link cloader's static library: a second copy of its handle
# map in a plugin is a bug waiting to happen (ARCHITECTURE.md §3).
add_library(pash-cloader-headers INTERFACE)
add_library(pash::cloader_headers ALIAS pash-cloader-headers)
target_include_directories(
    pash-cloader-headers
    SYSTEM INTERFACE
        "$<TARGET_PROPERTY:cloader,INTERFACE_INCLUDE_DIRECTORIES>"
)
target_compile_features(pash-cloader-headers INTERFACE cxx_std_20)

# ---------- CLI11 (header-only argument parser, part of the plugin API)
add_library(pash-vendor-cli11 INTERFACE)
add_library(CLI11::CLI11 ALIAS pash-vendor-cli11)
target_include_directories(
    pash-vendor-cli11
    SYSTEM INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/CLI11/include"
)
target_compile_features(pash-vendor-cli11 INTERFACE cxx_std_11)

# ---------- Monocypher (Argon2id, XChaCha20-Poly1305, crypto_wipe; used by algo)
# Upstream ships no CMake project, so it is wrapped here.
add_library(
    pash-vendor-monocypher
    STATIC
        Monocypher/src/monocypher.c
        Monocypher/src/monocypher.h
)
add_library(monocypher::monocypher ALIAS pash-vendor-monocypher)
target_include_directories(
    pash-vendor-monocypher
    SYSTEM PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/Monocypher/src"
)
set_target_properties(
    pash-vendor-monocypher
    PROPERTIES
        C_VISIBILITY_PRESET hidden
        POSITION_INDEPENDENT_CODE ON
)
