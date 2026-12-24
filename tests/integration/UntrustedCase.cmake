# A world-writable plugin must be reported as untrusted and never opened (ARCHITECTURE.md §9.7).
#
#   cmake -DPASH=<exe> -DPLUGIN=<a good plugin file> -DWORK_DIR=<scratch dir> -P UntrustedCase.cmake
cmake_minimum_required(VERSION 3.21)

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
# Never touch a real data home.
set(ENV{PASH_HOME} "${WORK_DIR}/home")
set(ENV{HOME} "${WORK_DIR}")
set(ENV{USERPROFILE} "${WORK_DIR}")
unset(ENV{PASH_CONFIG})
unset(ENV{PASH_USER})
# Never touch the real clipboard of the machine running the tests.
set(ENV{PASH_CLIPBOARD} "none")
get_filename_component(plugin_name "${PLUGIN}" NAME)
set(copy "${WORK_DIR}/${plugin_name}")
file(COPY_FILE "${PLUGIN}" "${copy}")
file(
    CHMOD "${copy}"
    PERMISSIONS
        OWNER_READ OWNER_WRITE OWNER_EXECUTE
        GROUP_READ GROUP_EXECUTE
        WORLD_READ WORLD_WRITE WORLD_EXECUTE
)

execute_process(
    COMMAND "${PASH}" --plugin-dir "${WORK_DIR}" plugins
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
# The status and name, then the path and the reason on the two lines below.
if(NOT code EQUAL 0 OR NOT out MATCHES "untrusted +test-good[^\n]*\n +[^\n]*\n +[^\n]*writable by everyone")
    message(FATAL_ERROR "expected the copy to be untrusted (exit ${code})\n--- stdout:\n${out}--- stderr:\n${err}")
endif()

# Its command must not exist: the file was never loaded.
execute_process(
    COMMAND "${PASH}" --plugin-dir "${WORK_DIR}" test-echo hi
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
if(NOT code EQUAL 2)
    message(FATAL_ERROR "expected 'unknown command' (exit 2), got exit ${code}\n--- stdout:\n${out}--- stderr:\n${err}")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
