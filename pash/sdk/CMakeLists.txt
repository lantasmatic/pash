set(sdk_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")

configure_file(
    include/pash/sdk/Version.h.in
    "${sdk_generated_include_dir}/pash/sdk/Version.h"
    @ONLY
)

# Sources are globbed (CONFIGURE_DEPENDS re-checks the glob on every build, so new files are
# picked up).
file(
    GLOB_RECURSE sdk_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

pash_add_library(
    sdk SHARED
    SOURCES
        ${sdk_sources}
        "${sdk_generated_include_dir}/pash/sdk/Version.h"
    PUBLIC_DEPS
        pash::core
        pash::console
        CLI11::CLI11
        cloader::headers
)
