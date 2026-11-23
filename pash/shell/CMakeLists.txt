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

pash_add_executable(
    pash
    SOURCES
        ${shell_sources}
        "${shell_generated_dir}/BuildConfig.h"
    DEPS
        pash::sdk
        cloader::cloader
        # CLI11 is private to the shell: the root parser and ArgParser. Plugins never see it (ARCHITECTURE.md §9.9).
        CLI11::CLI11
)

target_include_directories(
    pash
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${shell_generated_dir}"
)
