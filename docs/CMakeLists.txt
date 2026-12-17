# Doxygen documentation. Enabled with -DPASH_BUILD_DOCS=ON (the `docs` CMake preset does this);
# build the `pash-doc` target to produce the HTML in <build>/doxygen/html.

include(FetchContent)

find_package(Doxygen QUIET COMPONENTS dot)
if(NOT DOXYGEN_FOUND)
    message(WARNING "Doxygen was not found: the 'pash-doc' target will not be generated")
    return()
endif()

# Make our docs look nicer.
FetchContent_Declare(
    doxygen-awesome-css
    URL https://github.com/jothepro/doxygen-awesome-css/archive/refs/heads/main.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(doxygen-awesome-css)
FetchContent_GetProperties(doxygen-awesome-css SOURCE_DIR AWESOME_CSS_DIR)

set(PASH_DOC_OUTPUT_DIR "${PROJECT_BINARY_DIR}")
set(PASH_DOC_MAINPAGE "${PROJECT_SOURCE_DIR}/README.md")

# The public sources and the hand-written guides that the documentation must include. The
# architecture and development guides live next to this file; README.md is the main page.
set(PASH_DOC_INPUT_LIST
    "${PROJECT_SOURCE_DIR}/pash"
    "${PROJECT_SOURCE_DIR}/plugins"
    "${PROJECT_SOURCE_DIR}/README.md"
    "${PROJECT_SOURCE_DIR}/docs/ARCHITECTURE.md"
    "${PROJECT_SOURCE_DIR}/docs/DEVELOPMENT.md"
)
string(JOIN " " PASH_DOC_INPUT ${PASH_DOC_INPUT_LIST})

# Generate the Doxyfile
set(DOXYFILE_IN ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in)
set(DOXYFILE_OUT ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile)
configure_file(${DOXYFILE_IN} ${DOXYFILE_OUT} @ONLY)

add_custom_target(pash-doc
    COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Generating the API documentation with Doxygen (${PASH_DOC_OUTPUT_DIR}/html/index.html)"
    VERBATIM
)
