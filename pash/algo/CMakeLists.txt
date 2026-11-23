# Sources are globbed (CONFIGURE_DEPENDS re-checks the glob on every build, so new files are
# picked up). Platform files in src/posix/ and src/windows/ are compiled everywhere and guarded
# inside with PASH_PLATFORM_POSIX or PASH_PLATFORM_WINDOWS (top-level CMakeLists.txt).
file(
    GLOB_RECURSE algo_sources
    CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

pash_add_library(
    algo STATIC
    SOURCES
        ${algo_sources}
    PRIVATE_DEPS
        monocypher::monocypher
        $<$<BOOL:${PASH_PLATFORM_WINDOWS}>:bcrypt>
)
