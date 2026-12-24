# Target helpers shared by all PassBash components and plugins.
#
#   pash_configure_target(<target>)
#   pash_add_library(<name> STATIC|SHARED SOURCES ... [PUBLIC_DEPS ...] [PRIVATE_DEPS ...])
#   pash_add_executable(<target> SOURCES ... [DEPS ...])
#   pash_add_plugin(<name> SOURCES ... [DEPS ...] [OUTPUT_DIRECTORY <dir>] [NO_INSTALL])
#
# See ARCHITECTURE.md §9.1 (binary-boundary rules) and §13 (build system).
include_guard(GLOBAL)

include(GenerateExportHeader)
include("${CMAKE_CURRENT_LIST_DIR}/metadata.cmake")

# Compiler settings for every first-party target: C++20, warnings, and hidden
# visibility so that only explicitly exported symbols cross library boundaries.
function(pash_configure_target target)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "pash_configure_target: target '${target}' does not exist")
    endif()

    target_compile_features("${target}" PUBLIC cxx_std_20)

    target_precompile_headers(
        "${target}"
        PRIVATE
            <algorithm>
            <chrono>
            <filesystem>
            <format>
            <functional>
            <optional>
            <ostream>
            <string>
            <string_view>
            <system_error>
            <vector>
    )

    set_target_properties(
        "${target}"
        PROPERTIES
            CXX_VISIBILITY_PRESET hidden
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON
    )

    if(MSVC)
        target_compile_options(
            "${target}"
            PRIVATE
                $<$<COMPILE_LANGUAGE:C,CXX>:/W4>
                $<$<COMPILE_LANGUAGE:C,CXX>:/permissive->
                $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>
                $<$<COMPILE_LANGUAGE:C,CXX>:/Zc:__cplusplus>
                # C4251/C4275: exported classes holding or deriving from standard library
                # types. Harmless here: host and plugins share one toolchain and CRT.
                $<$<COMPILE_LANGUAGE:C,CXX>:/wd4251>
                $<$<COMPILE_LANGUAGE:C,CXX>:/wd4275>
        )
    else()
        target_compile_options(
            "${target}"
            PRIVATE
                $<$<COMPILE_LANGUAGE:C,CXX>:-Wall>
                $<$<COMPILE_LANGUAGE:C,CXX>:-Wextra>
                $<$<COMPILE_LANGUAGE:C,CXX>:-Wpedantic>
        )
    endif()
endfunction()

# Puts a target's artifacts into the staged build tree (see cmake/layout.cmake).
function(_pash_stage_target target)
    set_target_properties(
        "${target}"
        PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${PASH_OUTPUT_BINDIR}$<0:>"
            LIBRARY_OUTPUT_DIRECTORY "${PASH_OUTPUT_LIBDIR}$<0:>"
            ARCHIVE_OUTPUT_DIRECTORY "${PASH_OUTPUT_ARCHIVEDIR}$<0:>"
    )
endfunction()

# A PassBash component library, built from the conventional component layout:
#   <component>/include/pash/<name>/*.h   public headers
#   <component>/src/                      sources and private headers
#
# Creates target "pash-<name>" with alias "pash::<name>". A SHARED library also
# gets a generated <pash/<name>/Export.h> defining PASH_<NAME>_API, is staged
# and installed into the private library directory.
function(pash_add_library name kind)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "SOURCES;PUBLIC_DEPS;PRIVATE_DEPS")

    if(NOT kind MATCHES "^(STATIC|SHARED)$")
        message(FATAL_ERROR "pash_add_library(${name}): kind must be STATIC or SHARED, got '${kind}'")
    endif()

    set(target "pash-${name}")
    string(TOUPPER "${name}" upper_name)

    add_library("${target}" ${kind} ${arg_SOURCES})
    add_library("pash::${name}" ALIAS "${target}")
    pash_configure_target("${target}")

    target_include_directories(
        "${target}"
        PUBLIC
            "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
            "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>"
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(
        "${target}"
        PUBLIC ${arg_PUBLIC_DEPS}
        PRIVATE ${arg_PRIVATE_DEPS}
    )

    if(kind STREQUAL "SHARED")
        generate_export_header(
            "${target}"
            BASE_NAME "PASH_${upper_name}"
            EXPORT_MACRO_NAME "PASH_${upper_name}_API"
            EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/pash/${name}/Export.h"
        )
        target_sources("${target}" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include/pash/${name}/Export.h")

        set_target_properties(
            "${target}"
            PROPERTIES
                BUILD_WITH_INSTALL_RPATH ON
                INSTALL_RPATH "${PASH_RPATH_LIBRARY}"
                INSTALL_NAME_DIR "@rpath"
        )
        # Portable archives contain regular files only, including the private libraries.
        if(PASH_LAYOUT STREQUAL "fhs")
            set_target_properties("${target}" PROPERTIES VERSION "${PROJECT_VERSION}" SOVERSION "${PROJECT_VERSION_MAJOR}")
        endif()
        _pash_stage_target("${target}")
        pash_add_metadata("${target}" "${PROJECT_NAME} ${name} library")

        install(
            TARGETS "${target}"
            RUNTIME DESTINATION "${PASH_INSTALL_BINDIR}" # Windows DLLs live next to the executable
            LIBRARY DESTINATION "${PASH_INSTALL_LIBDIR}" NAMELINK_SKIP
        )
    endif()
endfunction()

# The pash executable: staged, installed, and able to find its private libraries.
function(pash_add_executable target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;DEPS")

    add_executable("${target}" ${arg_SOURCES})
    pash_configure_target("${target}")
    target_link_libraries("${target}" PRIVATE ${arg_DEPS})

    set_target_properties(
        "${target}"
        PROPERTIES
            BUILD_WITH_INSTALL_RPATH ON
            INSTALL_RPATH "${PASH_RPATH_EXECUTABLE}"
    )
    _pash_stage_target("${target}")

    if(target STREQUAL "pash")
        pash_add_metadata("${target}" "${PROJECT_NAME} Password Manager")
    else()
        pash_add_metadata("${target}" "${PROJECT_NAME} Updater")
    endif()

    install(TARGETS "${target}" RUNTIME DESTINATION "${PASH_INSTALL_BINDIR}")
endfunction()

# A plugin: a MODULE library named exactly <name> (ls.so, ls.dll, ls.dylib) that
# links only pash::sdk. By default it is staged and installed into the bundled
# plugin directory. OUTPUT_DIRECTORY builds it somewhere else instead (used by the
# test plugins); such plugins keep CMake's absolute build RPATH and are never
# installed.
function(pash_add_plugin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "NO_INSTALL" "OUTPUT_DIRECTORY" "SOURCES;DEPS")

    set(target "pash-plugin-${name}")

    add_library("${target}" MODULE ${arg_SOURCES})
    pash_configure_target("${target}")
    target_link_libraries("${target}" PRIVATE pash::sdk ${arg_DEPS})
    if(TARGET pash-asan-plugin)
        target_link_libraries("${target}" PRIVATE pash-asan-plugin)
    endif()

    set_target_properties(
        "${target}"
        PROPERTIES
            OUTPUT_NAME "${name}"
            PREFIX ""
            SUFFIX "${PASH_PLUGIN_SUFFIX}"
            ARCHIVE_OUTPUT_DIRECTORY "${PASH_OUTPUT_ARCHIVEDIR}$<0:>"
    )

    if(arg_OUTPUT_DIRECTORY)
        set_target_properties("${target}" PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${arg_OUTPUT_DIRECTORY}$<0:>")
    else()
        set_target_properties(
            "${target}"
            PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY "${PASH_OUTPUT_PLUGINDIR}$<0:>"
                BUILD_WITH_INSTALL_RPATH ON
                INSTALL_RPATH "${PASH_RPATH_PLUGIN}"
        )
        if(NOT arg_NO_INSTALL)
            pash_add_metadata("${target}" "${PROJECT_NAME} Command Plugin (${name})")
            install(TARGETS "${target}" LIBRARY DESTINATION "${PASH_INSTALL_PLUGINDIR}")
        endif()
    endif()
endfunction()
