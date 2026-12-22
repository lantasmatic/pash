set(shell_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(PASH_UPDATE_PUBLIC_KEY "" CACHE STRING "Ed25519 release public key (64 hex digits)")
if(PASH_UPDATE_PUBLIC_KEY)
    string(LENGTH "${PASH_UPDATE_PUBLIC_KEY}" key_length)
    if(NOT key_length EQUAL 64 OR NOT PASH_UPDATE_PUBLIC_KEY MATCHES "^[a-fA-F0-9]+$")
        message(FATAL_ERROR "Invalid PASH_UPDATE_PUBLIC_KEY")
    endif()
endif()
string(TOLOWER "${PASH_PLATFORM}" update_os)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" update_arch)
if(CMAKE_OSX_ARCHITECTURES)
    string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" update_arch)
elseif(CMAKE_VS_PLATFORM_NAME)
    string(TOLOWER "${CMAKE_VS_PLATFORM_NAME}" update_arch)
endif()
if(update_arch MATCHES "^(amd64|x86_64)$")
    set(update_arch x64)
elseif(update_arch STREQUAL "aarch64")
    set(update_arch arm64)
elseif(NOT update_arch MATCHES "^(x64|arm64)$")
    set(update_arch unsupported)
endif()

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

target_include_directories(pash-shell-internal SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/vendors/update")
target_link_libraries(pash-shell-internal PRIVATE monocypher::monocypher)

if(PASH_LAYOUT STREQUAL "portable")
    # Must run even when all of the host's DLLs have been moved aside.
    pash_add_executable(pash-updater SOURCES updater/main.cpp src/update/Package.cpp)
    target_include_directories(pash-updater PRIVATE src "${shell_generated_dir}")
    target_include_directories(pash-updater SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/vendors/update")
    set_property(TARGET pash-updater PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
