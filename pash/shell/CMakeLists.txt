set(shell_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")

configure_file(
    src/BuildConfig.h.in
    "${shell_generated_dir}/BuildConfig.h"
    @ONLY
)

if(WIN32)
    set(shell_platform_sources src/platform/PlatformWindows.cpp)
else()
    set(shell_platform_sources src/platform/PlatformPosix.cpp)
endif()

pash_add_executable(
    pash
    SOURCES
        src/main.cpp
        src/Shell.cpp
        src/Shell.h
        src/CommandRegistry.cpp
        src/CommandRegistry.h
        src/ContextImpl.cpp
        src/ContextImpl.h
        src/Dispatcher.cpp
        src/Dispatcher.h
        src/PluginManager.cpp
        src/PluginManager.h
        src/builtins/Builtins.cpp
        src/builtins/Builtins.h
        src/platform/Platform.h
        ${shell_platform_sources}
        src/BuildConfig.h.in
    DEPS
        pash::sdk
        cloader::cloader
)

target_include_directories(
    pash
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${shell_generated_dir}"
)
