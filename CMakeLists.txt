cmake_minimum_required(VERSION 3.21)

set(PASH_PROJECT_NAME "PassBash")
set(PASH_GITHUB_REPOSITORY "lantasmatic/pash" CACHE STRING "GitHub owner/repository for the homepage and releases")

project(
    ${PASH_PROJECT_NAME}
    VERSION 1.5.0
    DESCRIPTION "A light-weight cross-platform command-line password manager."
    HOMEPAGE_URL "https://github.com/${PASH_GITHUB_REPOSITORY}"
    LANGUAGES C CXX
)

set(PASH_VERSION "${PROJECT_VERSION}")
set(PASH_SDK_API_MAJOR "${PROJECT_VERSION_MAJOR}")
set(PASH_SDK_API_MINOR "${PROJECT_VERSION_MINOR}")
set(PASH_SDK_API_PATCH "${PROJECT_VERSION_PATCH}")

# Shared by the binary metadata and pash/sdk/Version.h.
set(PASH_COMPANY "Tony's Studio")
set(PASH_AUTHOR "Tony Lewis")
set(PASH_COPYRIGHT_YEAR "2026")

include(GNUInstallDirs)

# ========== DETECT PLATFORM
# The one place that decides the platform. CMake code tests the PASH_PLATFORM_* variables, and
# every C and C++ source in the tree gets the matching macros, defined to 1:
#   PASH_PLATFORM_WINDOWS   Windows
#   PASH_PLATFORM_MACOS     macOS
#   PASH_PLATFORM_LINUX     Linux
#   PASH_PLATFORM_POSIX     macOS and Linux: the code in src/posix/
# Exactly one of the first three is set. Sources test them with `#ifdef PASH_PLATFORM_...`,
# never with compiler macros such as _WIN32, __APPLE__ or __linux__. Feature tests (MADV_DONTDUMP,
# F_FULLFSYNC) and compiler tests (MSVC, _MSC_VER) are not platform tests and stay as they are.
set(PASH_PLATFORM_WINDOWS OFF)
set(PASH_PLATFORM_MACOS OFF)
set(PASH_PLATFORM_LINUX OFF)
set(PASH_PLATFORM_POSIX OFF)
if(WIN32)
    enable_language(RC)
    set(PASH_PLATFORM "WINDOWS")
    set(PASH_PLATFORM_WINDOWS ON)
elseif(APPLE)
    set(PASH_PLATFORM "MACOS")
    set(PASH_PLATFORM_MACOS ON)
    set(PASH_PLATFORM_POSIX ON)
elseif(UNIX)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(WARNING "${CMAKE_SYSTEM_NAME} is not a supported platform; trying the Linux code paths")
    endif()
    set(PASH_PLATFORM "LINUX")
    set(PASH_PLATFORM_LINUX ON)
    set(PASH_PLATFORM_POSIX ON)
else()
    message(FATAL_ERROR "Unsupported platform: ${CMAKE_SYSTEM_NAME}")
endif()

add_compile_definitions("PASH_PLATFORM_${PASH_PLATFORM}=1")
if(PASH_PLATFORM_POSIX)
    add_compile_definitions(PASH_PLATFORM_POSIX=1)
endif()

# ========== OPTIONS
option(PASH_BUILD_TESTS "Build the unit and integration tests" OFF)
option(PASH_BUILD_DOCS "Build the API documentation with Doxygen" OFF)

set(PASH_PLUGINS "all" CACHE STRING "Semicolon-separated list of plugins to build, or 'all' to build all of them")

if(PASH_PLATFORM_WINDOWS)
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
include(cmake/sanitizers.cmake) # PASH_SANITIZERS; before any target, vendors included

# ========== CONFIGURATION SUMMARY
message(STATUS "PassBash version ${PROJECT_VERSION} (SDK API ${PASH_SDK_API_MAJOR}.${PASH_SDK_API_MINOR})")
message(STATUS "PassBash platform: ${PASH_PLATFORM}")
message(STATUS "PassBash layout: ${PASH_LAYOUT} (bin='${PASH_INSTALL_BINDIR}', lib='${PASH_INSTALL_LIBDIR}', plugins='${PASH_INSTALL_PLUGINDIR}')")
message(STATUS "PassBash plugins: ${PASH_PLUGINS}")
message(STATUS "PassBash build tests: ${PASH_BUILD_TESTS}")
if(PASH_SANITIZERS)
    message(STATUS "PassBash sanitizers: ${PASH_SANITIZERS}")
endif()

# ========== BUILD
add_subdirectory(vendors) # 3rd-party dependencies
add_subdirectory(pash)    # main source code
add_subdirectory(plugins) # plugins

# ========== INSTALL
# Windows: the MSVC runtime goes next to pash.exe, so an installed folder runs on machines without the
# Visual C++ Redistributable (the release packages, .github/workflows/release.yml).
if(PASH_PLATFORM_WINDOWS)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${PASH_INSTALL_BINDIR}")
    include(InstallRequiredSystemLibraries)
endif()

# ========== DOCUMENTATION
if(PASH_BUILD_DOCS)
    add_subdirectory(docs)
endif()

if(PASH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
