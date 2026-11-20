# Runs pash once and checks its exit code and output. Used by pash_add_cli_test().
#
#   cmake -DPASH=<exe> -DARGS=<arg|arg|...> -DEXPECT_CODE=<n>
#         [-DEXPECT_STDOUT=<regex>]   some line of stdout must match
#         [-DEXPECT_STDERR=<regex>]   some line of stderr must match
#         [-DREJECT_STDERR=<regex>]   stderr must not match anywhere
#         -P RunCase.cmake
#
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

execute_process(
    COMMAND "${PASH}" ${args}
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
if(NOT "${REJECT_STDERR}" STREQUAL "" AND err MATCHES "${REJECT_STDERR}")
    string(APPEND problems "stderr matches '${REJECT_STDERR}' but must not\n")
endif()

if(NOT problems STREQUAL "")
    string(REPLACE ";" " " shown_args "${args}")
    message(FATAL_ERROR "pash ${shown_args}\n${problems}--- stdout:\n${out}--- stderr:\n${err}")
endif()
