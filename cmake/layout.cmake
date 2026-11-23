# Directory layout of the build and install trees (ARCHITECTURE.md §11.2).
#
# The build tree mirrors the install tree, so the freshly built executable finds
# its shared libraries and plugins without being installed.
#
# Results (all relative paths are relative to the install prefix):
#   PASH_INSTALL_BINDIR      the pash executable
#   PASH_INSTALL_LIBDIR      pash's private shared libraries
#   PASH_INSTALL_PLUGINDIR   bundled plugins
#   PASH_STAGE_DIR           build-tree directory that plays the role of the prefix
#   PASH_REL_PLUGIN_DIR      plugin directory relative to the executable (compiled into pash)
#   PASH_PLUGIN_SUFFIX       file suffix of plugin libraries
#   PASH_RPATH_EXECUTABLE    INSTALL_RPATH of the executable
#   PASH_RPATH_LIBRARY       INSTALL_RPATH of the shared libraries
#   PASH_RPATH_PLUGIN        INSTALL_RPATH of plugins
include_guard(GLOBAL)

if(PASH_LAYOUT STREQUAL "fhs")
    if(PASH_PLATFORM_WINDOWS)
        message(FATAL_ERROR "PASH_LAYOUT=fhs is not supported on Windows; use 'portable'")
    endif()
    set(PASH_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
    set(PASH_INSTALL_LIBDIR "${CMAKE_INSTALL_LIBDIR}/pash")
    set(PASH_INSTALL_PLUGINDIR "${PASH_INSTALL_LIBDIR}/plugins")
    set(PASH_STAGE_DIR "${CMAKE_BINARY_DIR}")
elseif(PASH_LAYOUT STREQUAL "portable")
    set(PASH_INSTALL_BINDIR ".")
    set(PASH_INSTALL_LIBDIR ".")
    set(PASH_INSTALL_PLUGINDIR "plugins")
    set(PASH_STAGE_DIR "${CMAKE_BINARY_DIR}/bin")
else()
    message(FATAL_ERROR "Unknown PASH_LAYOUT '${PASH_LAYOUT}'; expected 'fhs' or 'portable'")
endif()

# Lexical relative path from one install directory to another, "." if they are the same.
function(_pash_relative_path out from to)
    set(base "/pash-root/${from}")
    set(target "/pash-root/${to}")
    cmake_path(NORMAL_PATH base)
    cmake_path(NORMAL_PATH target)
    cmake_path(RELATIVE_PATH target BASE_DIRECTORY "${base}" OUTPUT_VARIABLE relative)
    string(REGEX REPLACE "/$" "" relative "${relative}")
    if(relative STREQUAL "")
        set(relative ".")
    endif()
    set(${out} "${relative}" PARENT_SCOPE)
endfunction()

_pash_relative_path(PASH_REL_PLUGIN_DIR "${PASH_INSTALL_BINDIR}" "${PASH_INSTALL_PLUGINDIR}")
_pash_relative_path(pash_exe_to_lib "${PASH_INSTALL_BINDIR}" "${PASH_INSTALL_LIBDIR}")
_pash_relative_path(pash_plugin_to_lib "${PASH_INSTALL_PLUGINDIR}" "${PASH_INSTALL_LIBDIR}")

# CMake's MODULE suffix on macOS is ".so"; DEVELOPMENT.md promises ".dylib".
if(PASH_PLATFORM_MACOS)
    set(PASH_PLUGIN_SUFFIX ".dylib")
else()
    set(PASH_PLUGIN_SUFFIX "${CMAKE_SHARED_MODULE_SUFFIX}")
endif()

if(PASH_PLATFORM_MACOS)
    set(pash_origin_exe "@executable_path")
    set(pash_origin_lib "@loader_path")
else()
    set(pash_origin_exe "$ORIGIN")
    set(pash_origin_lib "$ORIGIN")
endif()

function(_pash_rpath out origin relative)
    if(relative STREQUAL ".")
        set(${out} "${origin}" PARENT_SCOPE)
    else()
        set(${out} "${origin}/${relative}" PARENT_SCOPE)
    endif()
endfunction()

_pash_rpath(PASH_RPATH_EXECUTABLE "${pash_origin_exe}" "${pash_exe_to_lib}")
_pash_rpath(PASH_RPATH_PLUGIN "${pash_origin_lib}" "${pash_plugin_to_lib}")
set(PASH_RPATH_LIBRARY "${pash_origin_lib}")

# Build-tree output directories. The trailing "$<0:>" stops multi-config generators
# (Visual Studio, Xcode, Ninja Multi-Config) from appending a per-config subdirectory,
# which would break the relative layout.
set(PASH_OUTPUT_BINDIR "${PASH_STAGE_DIR}/${PASH_INSTALL_BINDIR}")
set(PASH_OUTPUT_LIBDIR "${PASH_STAGE_DIR}/${PASH_INSTALL_LIBDIR}")
set(PASH_OUTPUT_PLUGINDIR "${PASH_STAGE_DIR}/${PASH_INSTALL_PLUGINDIR}")
foreach(dir PASH_OUTPUT_BINDIR PASH_OUTPUT_LIBDIR PASH_OUTPUT_PLUGINDIR)
    cmake_path(NORMAL_PATH ${dir})
    string(REGEX REPLACE "/$" "" ${dir} "${${dir}}")
endforeach()
set(PASH_OUTPUT_ARCHIVEDIR "${CMAKE_BINARY_DIR}/archive")
