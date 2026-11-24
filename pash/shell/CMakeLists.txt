set(shell_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")

configure_file(
    src/BuildConfig.h.in
    "${shell_generated_dir}/BuildConfig.h"
    @ONLY
)

# Sources are globbed (CONFIGURE_DEPENDS re-checks the glob on every build, so new files are
# picked up). Platform files in src/platform/ are compiled everywhere and guarded inside with
# PASH_PLATFORM_POSIX or PASH_PLATFORM_WINDOWS (top-level CMakeLists.txt).
file(
    GLOB_RECURSE shell_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
list(REMOVE_ITEM shell_sources "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")

# Everything but main() is an internal static library, so the unit tests can link the shell's
# modules (dispatcher, session, REPL, ...) and drive them in-process. It is never installed.
add_library(pash-shell-internal STATIC ${shell_sources} "${shell_generated_dir}/BuildConfig.h")
pash_configure_target(pash-shell-internal)
target_include_directories(
    pash-shell-internal
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${shell_generated_dir}"
)
target_link_libraries(
    pash-shell-internal
    PUBLIC
        pash::sdk
        cloader::cloader
        # CLI11 is private to the shell: the root parser and ArgParser. Plugins never see it (ARCHITECTURE.md §9.9).
        CLI11::CLI11
    PRIVATE
        # SHGetKnownFolderPath and CoTaskMemFree, for the default data home.
        $<$<BOOL:${PASH_PLATFORM_WINDOWS}>:shell32>
        $<$<BOOL:${PASH_PLATFORM_WINDOWS}>:ole32>
)

pash_add_executable(
    pash
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
    DEPS
        pash-shell-internal
)
