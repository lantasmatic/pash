# The life of a vault, run one-shot through the real pash with the test plugins (ARCHITECTURE.md §5, §12.1):
# profiles are created, used, re-keyed, renamed and deleted, and every access level is exercised.
#
#   cmake -DPASH=<exe> -DPLUGINS=<test plugin dir> -DWORK_DIR=<scratch dir> -P VaultCase.cmake
#
# Passwords always come from --password-stdin: a developer's machine has a controlling terminal, and a prompt on it
# would wait forever. Destructive steps therefore pass --yes; the prompts themselves are covered by the unit tests.
cmake_minimum_required(VERSION 3.21)

set(home "${WORK_DIR}/home")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${home}")
set(ENV{PASH_HOME} "${home}")
set(ENV{HOME} "${WORK_DIR}")
set(ENV{USERPROFILE} "${WORK_DIR}")
unset(ENV{PASH_CONFIG})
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

set(alice "correct horse")
set(bob "bob's password")
set(bob_new "battery staple")

# ---------- shared settings and configured data home
file(WRITE "${home}/pash.conf" "auto-lock = 42\n")
step("legacy settings are ignored" CODE 0 STDOUT "^10\n" ARGS config auto-lock)
step("write the shared config" CODE 0 ARGS config default-home "~/My Data")
step("a different home sees the same setting" CODE 0 STDOUT "~/My Data" ARGS --home "${WORK_DIR}/other" config default-home)
unset(ENV{PASH_HOME})
set(ENV{PASH_CONFIG} "${home}/custom settings.conf")
step("a missing file ignores the global file" CODE 0 NOT_STDOUT "My Data" ARGS config default-home)
step("create the environment file" CODE 0 ARGS config default-home local-data)
step("relative to the selected file" CODE 0 STDOUT "home[/\\\\]local-data" ARGS config --home)
step("the option beats the environment" CODE 0 NOT_STDOUT "local-data" ARGS --config "${home}/other.conf" config default-home)
step("write the option file" CODE 0 ARGS --config "${home}/other.conf" config auto-lock 9)
step("read the option file" CODE 0 STDOUT "^9\n" ARGS --config "${home}/other.conf" config auto-lock)
step("environment file unchanged" CODE 0 STDOUT "^local-data\n" ARGS config default-home)
unset(ENV{PASH_CONFIG})
step("global file unchanged" CODE 0 STDOUT "~/My Data" ARGS config default-home)
step("create the configured directory" CODE 0 STDERR "does not exist" ARGS --yes profile list)
if(NOT IS_DIRECTORY "${WORK_DIR}/My Data")
    message(FATAL_ERROR "default-home was not created under the user home")
endif()
step("read the shared config after redirection" CODE 0 STDOUT "~/My Data" ARGS config default-home)
step("clear the override" CODE 0 ARGS config --unset default-home)
set(ENV{PASH_HOME} "${home}")

# ---------- creating profiles
step("no profiles yet" CODE 0 STDERR "no profiles yet" ARGS profile list)
step("commands that need a profile say how to make one" CODE 1 STDERR "hint: create one with 'pash profile create"
     ARGS test-profile)
step("a short master password is refused" CODE 1 STDIN "short\n" STDERR "at least 8 characters"
     ARGS --password-stdin profile create alice)
if(EXISTS "${home}/vault/alice")
    message(FATAL_ERROR "a refused profile left its directory behind")
endif()
step("create alice" CODE 0 STDIN "${alice}\n" ARGS --password-stdin profile create alice)
if(NOT EXISTS "${home}/vault/alice/pash.db")
    message(FATAL_ERROR "profile create wrote no vault")
endif()
step("names are unique ignoring case" CODE 1 STDIN "${alice}\n" STDERR "already exists"
     ARGS --password-stdin profile create Alice)
step("the only profile is the one in use" CODE 0 STDOUT "^\\* alice\n$" ARGS profile list)
step("profile info needs no password" CODE 0 STDOUT "key +Argon2id, 64 MiB, 3 passes, 1 lane" ARGS profile info)

# ---------- every access level
step("Profile access needs no password" CODE 0 STDOUT "profile alice has a vault" ARGS test-profile)
step("write a field" CODE 0 STDIN "${alice}\n" ARGS --password-stdin test-write /work/github user tony)
step("write a sensitive field" CODE 0 STDIN "${alice}\n" ARGS --password-stdin test-write /work/github password s3cret)
step("read it back, masked" CODE 0 STDIN "${alice}\n" STDOUT "\\$0 /work/github user=tony password=\\*\\*\\*\\*\\*\\*"
     NOT_STDOUT "s3cret" ARGS --password-stdin test-read)
step("read it back, shown" CODE 0 STDIN "${alice}\n" STDOUT "password=s3cret" ARGS --password-stdin test-read --show)
step("a wrong password exits 3" CODE 3 STDIN "wrong password\n" STDERR "wrong password"
     ARGS --password-stdin test-read)
step("no password at all exits 4" CODE 4 STDERR "no password on standard input" ARGS --password-stdin test-read)
step("--help never asks for a password" CODE 0 STDOUT "pash test-write" ARGS test-write --help)

# ---------- failures change nothing
step("a failing write" CODE 1 STDIN "${alice}\n" STDERR "failing on purpose" ARGS --password-stdin test-fail /half/done)
step("a throwing write" CODE 1 STDIN "${alice}\n" STDERR "internal error in plugin 'test-vault': failed on purpose"
     ARGS --password-stdin test-fail --throw /half/done)
step("neither left anything behind" CODE 0 STDIN "${alice}\n" NOT_STDOUT "/half" ARGS --password-stdin test-read)
step("asking for more access than declared is a plugin bug" CODE 1 STDIN "${alice}\n"
     STDERR "plugin 'test-vault' declared access read but requested write" ARGS --password-stdin test-greedy)

# ---------- several profiles
step("create bob" CODE 0 STDIN "${bob}\n" ARGS --password-stdin profile create bob)
step("with two profiles, one must be chosen" CODE 1 STDERR "several: alice, bob" ARGS test-profile)
step("-u chooses" CODE 0 STDOUT "profile bob" ARGS -u bob test-profile)
set(ENV{PASH_USER} "bob")
step("PASH_USER chooses" CODE 0 STDOUT "profile bob" ARGS test-profile)
step("-u beats PASH_USER" CODE 0 STDOUT "profile alice" ARGS -u alice test-profile)
unset(ENV{PASH_USER})
file(WRITE "${WORK_DIR}/.pash.conf" "default-profile = alice\n")
step("default-profile chooses" CODE 0 STDOUT "profile alice" ARGS test-profile)
step("profile list marks the default" CODE 0 STDOUT "\\* alice +\\(default\\)\n  bob\n" ARGS profile list)
file(REMOVE "${WORK_DIR}/.pash.conf")
step("an unknown profile gets a hint" CODE 1 STDERR "did you mean 'bob'" ARGS -u Bob test-profile)
step("each profile has its own password" CODE 3 STDIN "${alice}\n" ARGS -u bob --password-stdin test-read)

# ---------- a new master password
step("passwd with a wrong current password" CODE 3 STDIN "${alice}\n${bob_new}\n"
     ARGS -u bob --password-stdin profile passwd)
step("passwd" CODE 0 STDIN "${bob}\n${bob_new}\n" ARGS -u bob --password-stdin profile passwd)
step("the new password works" CODE 0 STDIN "${bob_new}\n" ARGS -u bob --password-stdin test-read)
step("the old one does not" CODE 3 STDIN "${bob}\n" ARGS -u bob --password-stdin test-read)
step("passwd --rehash" CODE 0 STDIN "${bob_new}\n${bob_new}\n" ARGS -u bob --password-stdin profile passwd --rehash)
step("passwd at the top level" CODE 0 STDIN "${bob_new}\n${bob}\n" ARGS -u bob --password-stdin passwd)
step("passwd at the top level took" CODE 0 STDIN "${bob}\n" ARGS -u bob --password-stdin test-read)
step("and back" CODE 0 STDIN "${bob}\n${bob_new}\n" ARGS -u bob --password-stdin passwd)

# ---------- rename and delete
step("rename" CODE 0 ARGS profile rename bob carol)
step("the old name is gone" CODE 1 STDERR "no profile named 'bob'" ARGS -u bob test-profile)
step("the new name opens with the same password" CODE 0 STDIN "${bob_new}\n" ARGS -u carol --password-stdin test-read)
step("rename onto an existing name" CODE 1 STDERR "already exists" ARGS profile rename carol ALICE)
step("delete with a wrong password" CODE 3 STDIN "${alice}\n" ARGS -y --password-stdin profile delete carol)
if(NOT EXISTS "${home}/vault/carol/pash.db")
    message(FATAL_ERROR "a refused delete removed the vault")
endif()
step("delete" CODE 0 STDIN "${bob_new}\n" ARGS -y --password-stdin profile delete carol)
if(EXISTS "${home}/vault/carol")
    message(FATAL_ERROR "profile delete left the directory behind")
endif()
step("only alice is left" CODE 0 STDOUT "^\\* alice\n$" ARGS profile list)

# ---------- PassBashPro profiles are recognised, never opened
file(MAKE_DIRECTORY "${home}/vault/old")
file(WRITE "${home}/vault/old/config" "x")
file(WRITE "${home}/vault/old/data" "x")
step("a PassBashPro profile is listed as such" CODE 0 STDOUT "old +\\(PassBashPro profile" ARGS profile list)
step("and not opened" CODE 1 STDERR "PassBashPro profile, which pash cannot open" ARGS -u old test-read)
step("it does not count as a second profile" CODE 0 STDOUT "profile alice" ARGS test-profile)
step("it can be deleted without a password" CODE 0 ARGS -y profile delete old)

# ---------- interactive-only commands and .pash.conf
step("profile use is for the interactive shell" CODE 2 STDERR "only available in the interactive shell"
     ARGS profile use alice)
step("so is lock" CODE 2 STDERR "only available in the interactive shell" ARGS lock)
file(WRITE "${WORK_DIR}/.pash.conf" "disabled-plugins = test-vault\n")
step("a disabled plugin's commands are gone" CODE 2 STDERR "unknown command" ARGS test-read)
file(REMOVE "${WORK_DIR}/.pash.conf")

file(REMOVE_RECURSE "${WORK_DIR}")
