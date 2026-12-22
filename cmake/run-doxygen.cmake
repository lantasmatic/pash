# Invoked by the 'pash-doc' target (docs/CMakeLists.txt) to run Doxygen and capture its output in
# a log file, so the build itself stays quiet. Expected -D arguments:
#   DOXYGEN_EXECUTABLE  path to the doxygen binary
#   DOXYFILE            path to the configured Doxyfile
#   PASH_DOC_LOG_FILE   where Doxygen's stdout (and any stderr) is written
#   WORKING_DIRECTORY   directory Doxygen runs from

foreach(required IN ITEMS DOXYGEN_EXECUTABLE DOXYFILE PASH_DOC_LOG_FILE WORKING_DIRECTORY)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "run-doxygen.cmake: ${required} must be defined")
    endif()
endforeach()

execute_process(
    COMMAND "${DOXYGEN_EXECUTABLE}" "${DOXYFILE}"
    WORKING_DIRECTORY "${WORKING_DIRECTORY}"
    RESULT_VARIABLE doxygen_result
    OUTPUT_FILE "${PASH_DOC_LOG_FILE}"
    ERROR_VARIABLE doxygen_stderr
)

# Warnings go to stderr; fold them into the same log so everything is in one place.
if(doxygen_stderr)
    file(APPEND "${PASH_DOC_LOG_FILE}" "${doxygen_stderr}")
endif()

if(NOT "${doxygen_result}" STREQUAL "0")
    message(FATAL_ERROR "Doxygen failed (${doxygen_result}); see ${PASH_DOC_LOG_FILE}")
endif()
