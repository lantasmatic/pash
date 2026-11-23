# Sources are globbed (CONFIGURE_DEPENDS re-checks the glob on every build, so new files are
# picked up). Platform files in src/posix/ and src/windows/ are compiled everywhere and guarded
# inside with PASH_PLATFORM_POSIX or PASH_PLATFORM_WINDOWS (top-level CMakeLists.txt).
file(
    GLOB_RECURSE core_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

# algo is public: the API takes algo::SecureString and algo::KdfParams, and UnlockedVault holds an
# algo::Key. Every binary that uses those types links its own static copy, which is harmless
# (ARCHITECTURE.md §3).
pash_add_library(
    core SHARED
    SOURCES
        ${core_sources}
    PUBLIC_DEPS
        pash::algo
    PRIVATE_DEPS
        tinyxml2::tinyxml2
)
