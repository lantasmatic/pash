# The basic commands end to end, run one-shot through the real pash with the bundled plugins (ARCHITECTURE.md §12):
# groups and entries are created, listed, searched, shown, moved and removed, and the vault on disk follows.
#
#   cmake -DPASH=<exe> -DPLUGINS=<test plugin dir> -DWORK_DIR=<scratch dir> -P CommandsCase.cmake
#
# The test plugins are loaded too, for test-write: no bundled command writes fields yet. Passwords always come from
# --password-stdin, and destructive steps pass --yes or -f: a developer's machine has a controlling terminal, and a
# prompt on it would wait forever. The prompts themselves are covered by the unit tests.
cmake_minimum_required(VERSION 3.21)

set(home "${WORK_DIR}/home")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${home}")
set(ENV{PASH_HOME} "${home}")
unset(ENV{PASH_USER})
unset(ENV{PASH_PLUGIN_PATH})
# Never touch the real clipboard of the machine running the tests.
set(ENV{PASH_CLIPBOARD} "none")

# step(<description> CODE <n> [STDIN <text>] [STDOUT <regex>] [STDERR <regex>] [NOT_STDOUT <regex>]
#      [NOT_STDERR <regex>] ARGS ...)
# Regexes match anywhere in the whole output.
function(step description)
    cmake_parse_arguments(PARSE_ARGV 1 s "" "CODE;STDIN;STDOUT;STDERR;NOT_STDOUT;NOT_STDERR" "ARGS")
    file(WRITE "${WORK_DIR}/stdin" "${s_STDIN}")
    execute_process(
        COMMAND "${PASH}" --plugin-dir "${PLUGINS}" -q ${s_ARGS}
        INPUT_FILE "${WORK_DIR}/stdin"
        RESULT_VARIABLE code
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
    string(REPLACE "\r" "" out "${out}")
    string(REPLACE "\r" "" err "${err}")

    set(problems "")
    if(NOT "${code}" STREQUAL "${s_CODE}")
        string(APPEND problems "exit code ${code}, expected ${s_CODE}\n")
    endif()
    if(DEFINED s_STDOUT AND NOT out MATCHES "${s_STDOUT}")
        string(APPEND problems "stdout does not match '${s_STDOUT}'\n")
    endif()
    if(DEFINED s_STDERR AND NOT err MATCHES "${s_STDERR}")
        string(APPEND problems "stderr does not match '${s_STDERR}'\n")
    endif()
    if(DEFINED s_NOT_STDOUT AND out MATCHES "${s_NOT_STDOUT}")
        string(APPEND problems "stdout matches '${s_NOT_STDOUT}' but must not\n")
    endif()
    if(DEFINED s_NOT_STDERR AND err MATCHES "${s_NOT_STDERR}")
        string(APPEND problems "stderr matches '${s_NOT_STDERR}' but must not\n")
    endif()
    if(NOT problems STREQUAL "")
        string(REPLACE ";" " " shown "${s_ARGS}")
        message(FATAL_ERROR "${description}\npash ${shown}\n${problems}--- stdout:\n${out}--- stderr:\n${err}")
    endif()
endfunction()


set(pw "correct horse")
set(in "${pw}\n")

step("create a profile" CODE 0 STDIN "${in}" ARGS --password-stdin profile create alice)

# ---------- groups and entries
step("mkdir needs -p for parents" CODE 1 STDIN "${in}" STDERR "add -p" ARGS --password-stdin mkdir /work/old)
step("mkdir -p" CODE 0 STDIN "${in}" ARGS --password-stdin mkdir -p /work/old /home)
step("touch" CODE 0 STDIN "${in}" ARGS --password-stdin touch /work/github /work/gitlab /home/mail)
step("fill a field" CODE 0 STDIN "${in}" ARGS --password-stdin test-write /work/github user tony)
step("fill a sensitive field" CODE 0 STDIN "${in}" ARGS --password-stdin test-write /work/github password hunter2)

# ---------- looking
step("ls: one per line into a pipe, groups first, no numbers" CODE 0 STDIN "${in}" STDOUT "^home/\nwork/\n$"
     ARGS --password-stdin ls)
step("ls -l" CODE 0 STDIN "${in}" STDOUT "group  0 items   old/\nentry  2 fields  github\nentry  0 fields  gitlab\n"
     ARGS --password-stdin ls -l /work)
step("tree" CODE 0 STDIN "${in}" STDOUT "^/work/\n├── old/\n.*\n1 group, 2 entries\n$" ARGS --password-stdin tree /work)
step("find" CODE 0 STDIN "${in}" STDOUT "^/work/github\n/work/gitlab\n$" ARGS --password-stdin find GIT)
step("find -a looks in values" CODE 0 STDIN "${in}" STDOUT "^/work/github\n$" ARGS --password-stdin find -a tony)
step("find -a never in sensitive values" CODE 1 STDIN "${in}" STDERR "nothing matches"
     ARGS --password-stdin find -a hunter2)
step("cat masks" CODE 0 STDIN "${in}" STDOUT "password  \\*\\*\\*\\*\\*\\*" NOT_STDOUT "hunter2"
     ARGS --password-stdin cat /work/github)
step("cat FIELD is the bare value" CODE 0 STDIN "${in}" STDOUT "^tony\n$" ARGS --password-stdin cat /work/github user)
step("cat of a sensitive FIELD needs --show" CODE 1 STDIN "${in}" STDERR "'password' is sensitive" NOT_STDOUT "."
     ARGS --password-stdin cat /work/github password)
step("cat --show" CODE 0 STDIN "${in}" STDOUT "^hunter2\n$" ARGS --password-stdin cat --show /work/github password)

# ---------- moving and removing
step("mv renames" CODE 0 STDIN "${in}" ARGS --password-stdin mv /work/github /work/gh)
step("mv moves into a group" CODE 0 STDIN "${in}" ARGS --password-stdin mv /work/gitlab /home)
step("mv never replaces" CODE 1 STDIN "${in}" STDERR "already exists" ARGS --password-stdin mv /work/gh /home/mail)
step("the moves are on disk" CODE 0 STDIN "${in}" STDOUT "^/work/gh\n$" ARGS --password-stdin find gh)
step("rm needs -r for a group" CODE 1 STDIN "${in}" STDERR "add -r" ARGS --password-stdin rm -f /work/old)
step("rm -f" CODE 0 STDIN "${in}" ARGS --password-stdin rm -f /work/gh /missing)
step("rm --yes -r" CODE 0 STDIN "${in}" ARGS -y --password-stdin rm -r /work)
step("what is left" CODE 0 STDIN "${in}" STDOUT "^/\n└── home/\n    ├── gitlab\n    └── mail\n" ARGS --password-stdin tree)

# ---------- no password needed
# CMake's regular expressions have no {n}.
string(REPEAT "[^\n]" 16 any16)
string(REPEAT "[A-Za-z]" 8 letters8)
step("generate" CODE 0 STDOUT "^${any16}\n$" ARGS generate -l 16)
step("generate -n" CODE 0 STDOUT "^${letters8}\n${letters8}\n$" ARGS generate -n 2 -l 8 --no-digits --no-symbols)
step("echo" CODE 0 STDOUT "^hello world\n$" ARGS echo hello world)
step("config set" CODE 0 ARGS config clipboard-clear 5)
step("config get" CODE 0 STDOUT "^5\n$" ARGS config clipboard-clear)
step("no clipboard in tests" CODE 1 STDERR "no clipboard is available" ARGS clip --text x)
step("interactive-only commands say so" CODE 2 STDERR "only available in the interactive shell" ARGS cd /home)

file(REMOVE_RECURSE "${WORK_DIR}")
