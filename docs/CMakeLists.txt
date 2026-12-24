# Doxygen documentation. Enabled with -DPASH_BUILD_DOCS=ON (the `docs` CMake preset does this);
# build the `pash-doc` target to produce the HTML in <build>/html.

if(NOT UNIX)
    message(WARNING "Generating the API documentation is not supported on this platform:"
                    "the 'pash-doc' target will not be generated")
    return()
endif()

include("${PROJECT_SOURCE_DIR}/cmake/shared-content.cmake")

# The documentation requires Doxygen at least this version. On non-Unix platforms we skip the
# target instead of trying to obtain a working Doxygen, but on Unix (Linux, macOS) a system
# Doxygen that is missing or older than this is replaced with the matching prebuilt binaries
# downloaded from the Doxygen GitHub release.
set(PASH_DOC_DOXYGEN_VERSION "1.18.0" CACHE STRING
    "Minimum Doxygen version used by the 'pash-doc' target")

find_package(Doxygen QUIET COMPONENTS dot)

set(_pash_doc_have_doxygen OFF)
if(DOXYGEN_FOUND)
    if (DOXYGEN_VERSION VERSION_GREATER_EQUAL "${PASH_DOC_DOXYGEN_VERSION}")
        set(_pash_doc_have_doxygen ON)
    else()
        message(WARNING "Found Doxygen ${DOXYGEN_VERSION} < 1.18.0, using prebuilt ${PASH_DOC_DOXYGEN_VERSION} for 'pash-doc'")
    endif()
endif()

if(NOT _pash_doc_have_doxygen)
    # GitHub release tags spell the version with underscores (1.18.0 -> Release_1_18_0) and ship
    # per-platform binaries. Each archive wraps its files in a single top-level "doxygen-<version>/"
    # folder, which FetchContent strips on extraction, so after extraction the binary sits at:
    #   Linux -> bin/doxygen,  macOS -> doxygen
    string(REPLACE "." "_" _pash_doc_doxygen_tag "${PASH_DOC_DOXYGEN_VERSION}")
    set(_pash_doc_release_url "https://github.com/doxygen/doxygen/releases/download/Release_${_pash_doc_doxygen_tag}")

    if(APPLE)
        if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            set(_pash_doc_doxygen_archive "doxygen-${PASH_DOC_DOXYGEN_VERSION}-mac-arm.zip")
        else()
            set(_pash_doc_doxygen_archive "doxygen-${PASH_DOC_DOXYGEN_VERSION}-mac-intel.zip")
        endif()
        set(_pash_doc_doxygen_exe "doxygen")
    else()
        set(_pash_doc_doxygen_archive "doxygen-${PASH_DOC_DOXYGEN_VERSION}.linux.bin.tar.gz")
        set(_pash_doc_doxygen_exe "bin/doxygen")
    endif()

    pash_shared_content(
        doxygen-bin "doxygen-${PASH_DOC_DOXYGEN_VERSION}-${CMAKE_HOST_SYSTEM_NAME}-${CMAKE_HOST_SYSTEM_PROCESSOR}"
        URL "${_pash_doc_release_url}/${_pash_doc_doxygen_archive}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(doxygen-bin SOURCE_DIR _pash_doc_doxygen_dir)

    # Resolve the binary, tolerating a CMake version that keeps rather than strips the top folder.
    set(DOXYGEN_EXECUTABLE "")
    foreach(_pash_doc_doxygen_root IN ITEMS "" "doxygen-${PASH_DOC_DOXYGEN_VERSION}/")
        set(_pash_doc_doxygen_candidate "${_pash_doc_doxygen_dir}/${_pash_doc_doxygen_root}${_pash_doc_doxygen_exe}")
        if(EXISTS "${_pash_doc_doxygen_candidate}")
            set(DOXYGEN_EXECUTABLE "${_pash_doc_doxygen_candidate}")
            break()
        endif()
    endforeach()
    if(NOT DOXYGEN_EXECUTABLE)
        message(FATAL_ERROR "Downloaded Doxygen ${PASH_DOC_DOXYGEN_VERSION} has no '${_pash_doc_doxygen_exe}' under ${_pash_doc_doxygen_dir}")
    endif()
    message(STATUS "Using downloaded Doxygen ${PASH_DOC_DOXYGEN_VERSION}: ${DOXYGEN_EXECUTABLE}")
endif()

# Make our docs look nicer.
pash_shared_content(
    doxygen-awesome-css "doxygen-awesome-css-main"
    URL https://github.com/jothepro/doxygen-awesome-css/archive/refs/heads/main.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_GetProperties(doxygen-awesome-css SOURCE_DIR AWESOME_CSS_DIR)

set(PASH_DOC_OUTPUT_DIR "${PROJECT_BINARY_DIR}")
set(PASH_DOC_MAINPAGE "${PROJECT_SOURCE_DIR}/README.md")
set(PASH_DOC_LOG_FILE "${PASH_DOC_OUTPUT_DIR}/doxygen.log")

# The public sources and the hand-written guides that the documentation must include. The
# architecture and development guides live next to this file; README.md is the main page.
set(PASH_DOC_INPUT_LIST
    "${PROJECT_SOURCE_DIR}/pash"
    "${PROJECT_SOURCE_DIR}/plugins"
    "${PROJECT_BINARY_DIR}/pash/sdk/include/pash/sdk/Version.h"
    "${PROJECT_SOURCE_DIR}/README.md"
    "${PROJECT_SOURCE_DIR}/CONTRIBUTING.md"
    "${PROJECT_SOURCE_DIR}/docs/USER_GUIDE.md"
    "${PROJECT_SOURCE_DIR}/docs/ARCHITECTURE.md"
    "${PROJECT_SOURCE_DIR}/docs/DEVELOPMENT.md"
)
string(JOIN " " PASH_DOC_INPUT ${PASH_DOC_INPUT_LIST})

# Extend the installed Doxygen header so its scripts and theme hooks stay up to date.
execute_process(
    COMMAND "${DOXYGEN_EXECUTABLE}" -w html header.html footer.html doxygen.css
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY
)
file(READ "${CMAKE_CURRENT_BINARY_DIR}/header.html" header)
set(title_area "<div id=\"titlearea\">")
string(REPLACE "${title_area}"
    "${title_area}
<a class=\"github-badge\" href=\"${PROJECT_HOMEPAGE_URL}\" aria-label=\"View $projectname on GitHub\">GitHub &#8599;</a>"
    header "${header}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/header.html" "${header}")

# Generate the Doxyfile
set(DOXYFILE_IN ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in)
set(DOXYFILE_OUT ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile)
configure_file(${DOXYFILE_IN} ${DOXYFILE_OUT} @ONLY)

add_custom_target(pash-doc
    COMMAND "${CMAKE_COMMAND}"
        "-DDOXYGEN_EXECUTABLE=${DOXYGEN_EXECUTABLE}"
        "-DDOXYFILE=${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
        "-DPASH_DOC_LOG_FILE=${PASH_DOC_LOG_FILE}"
        "-DWORKING_DIRECTORY=${PROJECT_SOURCE_DIR}"
        -P "${PROJECT_SOURCE_DIR}/cmake/run-doxygen.cmake"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Generating the API documentation with Doxygen (${PASH_DOC_OUTPUT_DIR}/html/index.html); log: ${PASH_DOC_LOG_FILE}"
    VERBATIM
)
