# Runs pash once and checks its exit code and output. Used by pash_add_cli_test().
#
#   cmake -DPASH=<exe> -DARGS=<arg|arg|...> -DEXPECT_CODE=<n> -DHOME_DIR=<dir>
#         [-DEXPECT_STDOUT=<regex>]   some line of stdout must match
#         [-DEXPECT_STDERR=<regex>]   some line of stderr must match
#         [-DREJECT_STDOUT=<regex>]   stdout must not match anywhere
#         [-DREJECT_STDERR=<regex>]   stderr must not match anywhere
#         [-DSTDIN=<text>]            standard input; "\n" stands for a line break
#         [-DCONFIG=<text>]           written to <HOME_DIR>/.pash.conf; "\n" stands for a line break
#         -P RunCase.cmake
#
# Every case runs in a fresh, empty PASH_HOME (HOME_DIR), so tests never touch a real data home, and
# with stdin redirected from a file, so pash never sees a terminal there and never waits for input.
# Regexes are matched line by line, so ^ and $ anchor to a single line.
cmake_minimum_required(VERSION 3.21)

function(_pash_any_line_matches out text regex)
    string(REPLACE ";" "\\;" text "${text}")
    string(REPLACE "\n" ";" lines "${text}")
    foreach(line IN LISTS lines)
        if(line MATCHES "${regex}")
            set(${out} TRUE PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out} FALSE PARENT_SCOPE)
endfunction()

string(REPLACE "|" ";" args "${ARGS}")

file(REMOVE_RECURSE "${HOME_DIR}")
file(MAKE_DIRECTORY "${HOME_DIR}")
set(ENV{PASH_HOME} "${HOME_DIR}")
set(ENV{HOME} "${HOME_DIR}")
set(ENV{USERPROFILE} "${HOME_DIR}")
unset(ENV{PASH_CONFIG})
unset(ENV{PASH_USER})
unset(ENV{PASH_PLUGIN_PATH})
# Never touch the real clipboard of the machine running the tests.
set(ENV{PASH_CLIPBOARD} "none")

if(NOT "${CONFIG}" STREQUAL "")
    string(REPLACE "\\n" "\n" config "${CONFIG}")
    file(WRITE "${HOME_DIR}/.pash.conf" "${config}\n")
endif()

string(REPLACE "\\n" "\n" stdin "${STDIN}")
set(stdin_file "${HOME_DIR}.stdin")
file(WRITE "${stdin_file}" "${stdin}")

execute_process(
    COMMAND "${PASH}" ${args}
    INPUT_FILE "${stdin_file}"
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
)
string(REPLACE "\r" "" out "${out}")
string(REPLACE "\r" "" err "${err}")

set(problems "")
if(NOT "${code}" STREQUAL "${EXPECT_CODE}")
    string(APPEND problems "exit code ${code}, expected ${EXPECT_CODE}\n")
endif()
if(NOT "${EXPECT_STDOUT}" STREQUAL "")
    _pash_any_line_matches(matched "${out}" "${EXPECT_STDOUT}")
    if(NOT matched)
        string(APPEND problems "no line of stdout matches '${EXPECT_STDOUT}'\n")
    endif()
endif()
if(NOT "${EXPECT_STDERR}" STREQUAL "")
    _pash_any_line_matches(matched "${err}" "${EXPECT_STDERR}")
    if(NOT matched)
        string(APPEND problems "no line of stderr matches '${EXPECT_STDERR}'\n")
    endif()
endif()
if(NOT "${REJECT_STDOUT}" STREQUAL "" AND out MATCHES "${REJECT_STDOUT}")
    string(APPEND problems "stdout matches '${REJECT_STDOUT}' but must not\n")
endif()
if(NOT "${REJECT_STDERR}" STREQUAL "" AND err MATCHES "${REJECT_STDERR}")
    string(APPEND problems "stderr matches '${REJECT_STDERR}' but must not\n")
endif()

if(NOT problems STREQUAL "")
    string(REPLACE ";" " " shown_args "${args}")
    message(FATAL_ERROR "pash ${shown_args}\n${problems}--- stdout:\n${out}--- stderr:\n${err}")
endif()

file(REMOVE_RECURSE "${HOME_DIR}")
file(REMOVE "${stdin_file}")
