cmake_minimum_required(VERSION 3.21)

set(PASH_PROJECT_NAME "PassBash")

include(version.cmake)
include(cmake/common.cmake)

project(
    ${PASH_PROJECT_NAME}
    VERSION "${PASH_VERSION}"
    DESCRIPTION "A light-weight cross-platform command-line password manager."
    HOMEPAGE_URL "https://github.com/Lord-Turmoil/pash"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)

# ========== OPTIONS
option(PASH_BUILD_TESTS      "Build the unit tests" OFF)

# ========== BUILD
add_subdirectory(vendors)   # 3rd-party dependencies
add_subdirectory(pash)      # main source code
add_subdirectory(plugins)   # plugins