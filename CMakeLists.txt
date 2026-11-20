cmake_minimum_required(VERSION 3.21)

set(PASH_PROJECT_NAME "PassBash")

include(common.cmake)

project(
    ${PASH_PROJECT_NAME}
    VERSION 0.1.0
    DESCRIPTION "A light-weight cross-platform command-line password manager."
    HOMEPAGE_URL "https://github.com/Lord-Turmoil/pash"
    LANGUAGES C CXX
)

set(PASH_VERSION "${PROJECT_VERSION}")
set(PASH_SDK_API_MAJOR "${PROJECT_VERSION_MAJOR}")
set(PASH_SDK_API_MINOR "${PROJECT_VERSION_MINOR}")
set(PASH_SDK_API_PATCH "${PROJECT_VERSION_PATCH}")

include(GNUInstallDirs)

# ========== OPTIONS
option(PASH_BUILD_TESTS "Build the unit and integration tests" OFF)

set(PASH_PLUGINS "all" CACHE STRING "Semicolon-separated list of plugins to build, or 'all' to build all of them")

if(WIN32)
    set(pash_default_layout "portable")
else()
    set(pash_default_layout "fhs")
endif()
set(PASH_LAYOUT "${pash_default_layout}" CACHE STRING "Install layout: 'fhs' (bin/ + lib/pash/) or 'portable' (one folder)")
set_property(CACHE PASH_LAYOUT PROPERTY STRINGS fhs portable)

# ========== LANGUAGE AND TOOLCHAIN
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Static libraries are linked into the shared ones, so everything is position independent.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Host and plugins exchange C++ objects across DLL boundaries, which requires one shared CRT (ARCHITECTURE.md §9.1).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()

include(cmake/layout.cmake)
include(cmake/common.cmake)

# ========== CONFIGURATION SUMMARY
message(STATUS "PassBash version ${PROJECT_VERSION} (SDK API ${PASH_SDK_API_MAJOR}.${PASH_SDK_API_MINOR})")
message(STATUS "PassBash layout: ${PASH_LAYOUT} (bin='${PASH_INSTALL_BINDIR}', lib='${PASH_INSTALL_LIBDIR}', plugins='${PASH_INSTALL_PLUGINDIR}')")
message(STATUS "PassBash plugins: ${PASH_PLUGINS}")
message(STATUS "PassBash build tests: ${PASH_BUILD_TESTS}")

# ========== BUILD
add_subdirectory(vendors) # 3rd-party dependencies
add_subdirectory(pash)    # main source code
add_subdirectory(plugins) # plugins

if(PASH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
