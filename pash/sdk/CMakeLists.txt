set(sdk_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")

configure_file(
    include/pash/sdk/Version.h.in
    "${sdk_generated_include_dir}/pash/sdk/Version.h"
    @ONLY
)

pash_add_library(
    sdk SHARED
    SOURCES
        include/pash/sdk/Access.h
        include/pash/sdk/Command.h
        include/pash/sdk/Context.h
        include/pash/sdk/Error.h
        include/pash/sdk/ExitCode.h
        include/pash/sdk/Handshake.h
        include/pash/sdk/Plugin.h
        include/pash/sdk/SimpleCommand.h
        include/pash/sdk/sdk.h
        "${sdk_generated_include_dir}/pash/sdk/Version.h"
        src/Access.cpp
        src/Command.cpp
        src/Context.cpp
        src/Error.cpp
        src/Plugin.cpp
    PUBLIC_DEPS
        pash::core
        pash::console
        CLI11::CLI11
        pash::cloader_headers
)
