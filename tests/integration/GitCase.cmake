# Two devices sharing one vault through a bare git repository, end to end, run one-shot through the real pash with the
# bundled plugins (ARCHITECTURE.md §12.2): share, clone, change both, merge, sync both, and keep one side.
#
#   cmake -DPASH=<exe> -DGIT=<git> -DWORK_DIR=<scratch dir> -P GitCase.cmake
#
# Passwords come from --password-stdin and destructive steps pass --yes, so nothing waits for a terminal: pash asks its
# confirmations on the controlling terminal even when stdin is redirected, and a developer's machine has one, so a step
# that expects "no terminal to ask" would wait there forever instead. That refusal is covered by the unit tests
# (tests/commands/TestGit.cpp). git never sees the machine's own configuration, credential helpers or askpass programs,
# and never asks for anything.
cmake_minimum_required(VERSION 3.21)

set(a "${WORK_DIR}/a") # one data home per device
set(b "${WORK_DIR}/b")
set(remote "${WORK_DIR}/vault.git")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${a}" "${b}")

unset(ENV{PASH_HOME})
set(ENV{HOME} "${WORK_DIR}")
set(ENV{USERPROFILE} "${WORK_DIR}")
unset(ENV{PASH_CONFIG})
unset(ENV{PASH_USER})
unset(ENV{PASH_PLUGIN_PATH})
set(ENV{PASH_CLIPBOARD} "none")
set(ENV{GIT_CONFIG_NOSYSTEM} "1")
set(ENV{GIT_CONFIG_GLOBAL} "${WORK_DIR}/gitconfig")
set(ENV{GIT_TERMINAL_PROMPT} "0")
foreach(variable GIT_ASKPASS SSH_ASKPASS GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE)
    unset(ENV{${variable}})
endforeach()
file(WRITE "${WORK_DIR}/gitconfig" "[init]\n\tdefaultBranch = main\n")
# The git found at configure time, through the setting rather than PATH.
file(WRITE "${WORK_DIR}/.pash.conf" "git.program = ${GIT}\n")

execute_process(COMMAND "${GIT}" init -q --bare "${remote}" RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "cannot make the bare repository ${remote}")
endif()

# step(<description> CODE <n> [STDIN <text>] [STDOUT <regex>] [STDERR <regex>] [NOT_STDOUT <regex>]
#      [NOT_STDERR <regex>] ARGS ...)
# Regexes match anywhere in the whole output.
function(step description)
    cmake_parse_arguments(PARSE_ARGV 1 s "" "CODE;STDIN;STDOUT;STDERR;NOT_STDOUT;NOT_STDERR" "ARGS")
    file(WRITE "${WORK_DIR}/stdin" "${s_STDIN}")
    execute_process(
        COMMAND "${PASH}" ${s_ARGS}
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

# ---------- the first device shares its vault
step("create a profile" CODE 0 STDIN "${in}" ARGS --home "${a}" --password-stdin profile create alice)
step("fill it" CODE 0 STDIN "${in}" ARGS --home "${a}" --password-stdin mkdir -p /work)
step("a field" CODE 0 STDIN "${in}" ARGS --home "${a}" --password-stdin edit /work/github user tony)
step("git init" CODE 0 STDERR "profile 'alice' is a git repository now, with the vault committed"
     ARGS --home "${a}" git init "${remote}")
step("status before sharing" CODE 0 STDOUT "sync +not shared yet" ARGS --home "${a}" git status)
step("git sync shares it" CODE 0 STDERR "shared the vault on origin/main" ARGS --home "${a}" git sync)
step("no password asked: git works on the encrypted file" CODE 0 STDOUT "Add the vault" ARGS --home "${a}" git log)

# ---------- the second device clones it
step("git clone, named after the URL" CODE 0 STDERR "cloned profile 'vault'" ARGS --home "${b}" git clone "${remote}")
step("git clone, named" CODE 0 STDERR "cloned profile 'alice'.*use it with: pash -u alice ls"
     ARGS --home "${b}" git clone "${remote}" alice)
step("the clone opens with the same password" CODE 0 STDIN "${in}" STDOUT "^tony\n$"
     ARGS --home "${b}" -u alice --password-stdin cat /work/github user)

# ---------- both change it
step("the first changes an entry" CODE 0 STDIN "${in}"
     ARGS --home "${a}" --password-stdin edit /work/github user from-a)
step("and adds one" CODE 0 STDIN "${in}" ARGS --home "${a}" --password-stdin touch /work/only-a)
step("and shares that" CODE 0 STDERR "pushed 1 commit to origin/main" ARGS --home "${a}" git sync)
step("the second changes the same entry" CODE 0 STDIN "${in}"
     ARGS --home "${b}" -u alice --password-stdin edit /work/github user from-b)
step("and adds another" CODE 0 STDIN "${in}" ARGS --home "${b}" -u alice --password-stdin touch /work/only-b)
step("git sync stops: both changed it" CODE 1 STDERR "the vault changed both here and on origin/main"
     ARGS --home "${b}" -u alice git sync)
step("git status says so, offline" CODE 0 STDOUT "1 commit to push and 1 to pull"
     ARGS --home "${b}" -u alice git status)

# ---------- merged, then shared both ways
step("git merge" CODE 0 STDIN "${in}"
     STDERR "merged origin/main: 1 change taken, 1 conflict\n  /work/github: changed on both sides; the version on origin/main is /work/github \\(remote\\)"
     ARGS --home "${b}" -u alice --password-stdin git merge)
step("the merge goes to the remote" CODE 0 STDERR "pushed 2 commits to origin/main"
     ARGS --home "${b}" -u alice git sync)
step("and to the first device" CODE 0 STDERR "pulled 2 commits from origin/main; the vault changed"
     ARGS --home "${a}" git sync)
set(merged "^github\ngithub \\(remote\\)\nonly-a\nonly-b\n$")
step("the first device has both" CODE 0 STDIN "${in}" STDOUT "${merged}" ARGS --home "${a}" --password-stdin ls /work)
step("and so has the second" CODE 0 STDIN "${in}" STDOUT "${merged}"
     ARGS --home "${b}" -u alice --password-stdin ls /work)
step("this device's version where both changed it" CODE 0 STDIN "${in}" STDOUT "^from-b\n$"
     ARGS --home "${a}" --password-stdin cat /work/github user)
step("the other beside it" CODE 0 STDIN "${in}" STDOUT "^from-a\n$"
     ARGS --home "${a}" --password-stdin cat "/work/github (remote)" user)
step("the history has the merge" CODE 0 STDOUT "Merge origin/main" ARGS --home "${a}" git log -n 1)

# ---------- keeping one side
step("the first device changes it again" CODE 0 STDIN "${in}" ARGS --home "${a}" --password-stdin touch /work/a2)
step("and shares it" CODE 0 ARGS --home "${a}" git sync)
step("so does the second" CODE 0 STDIN "${in}" ARGS --home "${b}" -u alice --password-stdin touch /work/b2)
step("which stops again" CODE 1 ARGS --home "${b}" -u alice git sync)
step("git sync --take-remote" CODE 0 STDERR "took the vault from origin/main; this device's stays in the history"
     ARGS --home "${b}" -u alice --yes git sync --take-remote)
step("the remote's vault, without this device's change" CODE 0 STDIN "${in}" STDOUT "a2" NOT_STDOUT "b2"
     ARGS --home "${b}" -u alice --password-stdin ls /work)

# ---------- what git keeps
execute_process(COMMAND "${GIT}" --git-dir "${remote}" ls-tree --name-only main OUTPUT_VARIABLE shared)
if(NOT shared STREQUAL ".gitattributes\n.gitignore\npash.db\n")
    message(FATAL_ERROR "the remote holds more than the vault and pash's two files:\n${shared}")
endif()
execute_process(COMMAND "${GIT}" --git-dir "${remote}" log --format=%s main OUTPUT_VARIABLE subjects)
if(subjects MATCHES "github|only-|work")
    message(FATAL_ERROR "a commit message names an entry:\n${subjects}")
endif()
