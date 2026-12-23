# Third-party dependencies (ARCHITECTURE.md §13).
#
# Everything here is static and position independent, or header-only, and is
# never installed: vendored subprojects are added with EXCLUDE_FROM_ALL, which
# also leaves their install() rules out of PassBash's install.

# Directory-scoped: vendored libraries are always static. Never set this globally
# (ARCHITECTURE.md §9.1).
set(BUILD_SHARED_LIBS OFF)

# ---------- CLI11 (header-only argument parser)
# Private to the shell: the root parser and the parser of command arguments. Never part of the
# plugin API, so plugins and the SDK do not compile against it (ARCHITECTURE.md §9.9).
add_library(pash-vendor-cli11 INTERFACE)
add_library(CLI11::CLI11 ALIAS pash-vendor-cli11)
target_include_directories(
    pash-vendor-cli11
    SYSTEM INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/CLI11/include"
)
target_compile_features(pash-vendor-cli11 INTERFACE cxx_std_11)

# ---------- cloader (plugin loading)
# Two targets (ARCHITECTURE.md §3):
#   cloader::cloader  the static library, linked only into the executable;
#   cloader::headers  Loadable and the factory macros, for the SDK and plugins, so
#                     that no plugin carries a second copy of the loader's state.
# As a subproject cloader adds only these targets: its tests, examples and install
# rules are off by default, and it leaves global settings alone.
add_subdirectory(cloader EXCLUDE_FROM_ALL)

# ---------- json (GitHub release metadata and signed manifests)
add_library(pash-vendor-json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS pash-vendor-json)
target_include_directories(
    pash-vendor-json
    SYSTEM INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/json/single_include"
)

# ---------- Monocypher (Argon2id, XChaCha20-Poly1305, crypto_wipe; used by algo)
# Upstream ships no CMake project, so it is wrapped here.
# Monocypher expose no version macros.
set(PASH_MONOCYPHER_VERSION "4.0.3" PARENT_SCOPE)
add_library(
    pash-vendor-monocypher
    STATIC
        Monocypher/src/monocypher.c
        Monocypher/src/optional/monocypher-ed25519.c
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
# Every unlock runs Argon2id over 64 MiB. Unoptimised, that is about 5x slower (0.6 s instead of 0.12 s), so
# Monocypher is optimised in Debug builds too. Not on MSVC, whose Debug /RTC1 cannot be combined with /O2.
target_compile_options(
    pash-vendor-monocypher
    PRIVATE
        $<$<AND:$<CONFIG:Debug>,$<NOT:$<C_COMPILER_ID:MSVC>>>:-O2>
)

# ---------- PicoSHA2 (archive and file checksums in the shell and standalone updater)
# PicoSHA2 expose no version macros.
set(PASH_PICOSHA2_VERSION "1.0.1" PARENT_SCOPE)
add_library(pash-vendor-picosha2 INTERFACE)
add_library(PicoSHA2::PicoSHA2 ALIAS pash-vendor-picosha2)
target_include_directories(
    pash-vendor-picosha2
    SYSTEM INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/PicoSHA2"
)

# ---------- tinyxml2 (vault payload codec, used privately by core)
set(tinyxml2_BUILD_TESTING OFF)
set(tinyxml2_SHARED_LIBS OFF)
add_subdirectory(tinyxml2 EXCLUDE_FROM_ALL)
