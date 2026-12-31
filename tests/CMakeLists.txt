# Unit and integration tests (ARCHITECTURE.md §13). Enabled with -DPASH_BUILD_TESTS=ON.
#
# All test configurations share the same pinned doctest checkout.
include("${PROJECT_SOURCE_DIR}/cmake/shared-content.cmake")

set(DOCTEST_NO_INSTALL ON)
set(DOCTEST_WITH_TESTS OFF)
set(doctest_tag v2.5.3)
pash_shared_content(
    doctest "doctest-${doctest_tag}-src"
    GIT_REPOSITORY https://github.com/doctest/doctest
    GIT_TAG ${doctest_tag}
    GIT_SHALLOW TRUE
)

# ---------- unit tests
# One binary for every suite directory, and one CTest test for each of its files (below). Sources are
# globbed (CONFIGURE_DEPENDS re-checks the glob on every build, so new test files are picked up, and
# get their CTest test at that re-configure). tests/plugins/ holds separate libraries, below.
set(unit_test_suites algo console core sdk shell)
set(unit_test_patterns)
foreach(suite IN LISTS unit_test_suites)
    list(APPEND unit_test_patterns "${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.cpp")
endforeach()
file(GLOB unit_test_sources CONFIGURE_DEPENDS ${unit_test_patterns})

# The bundled plugins' tests: commands/Test<Plugin>.cpp tests the plugin of that name, through a real shell that
# loads it from the build tree (commands/CommandTest.h). A plugin left out of PASH_PLUGINS takes its tests with it.
file(GLOB command_test_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.h"
     "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.cpp")
set(tested_plugins)
foreach(source IN LISTS command_test_files)
    get_filename_component(stem "${source}" NAME_WE)
    if(source MATCHES "\\.cpp$" AND stem MATCHES "^Test")
        string(REGEX REPLACE "^Test" "" plugin "${stem}")
        string(REGEX REPLACE "([a-z0-9])([A-Z])" "\\1-\\2" plugin "${plugin}")
        string(TOLOWER "${plugin}" plugin)
        if(NOT TARGET "pash-plugin-${plugin}")
            continue()
        endif()
        list(APPEND tested_plugins "${plugin}")
    endif()
    list(APPEND unit_test_sources "${source}")
endforeach()

# The console's internals are hidden in its shared library. The console suite compiles the internal
# sources it tests directly; they define nothing exported, so they do not clash with the library.
set(console_tested_sources
    "${PROJECT_SOURCE_DIR}/pash/console/src/EditBuffer.cpp"
    "${PROJECT_SOURCE_DIR}/pash/console/src/Renderer.cpp"
)

add_executable(pash-unit-tests ${unit_test_sources} ${console_tested_sources})
pash_configure_target(pash-unit-tests)
target_include_directories(
    pash-unit-tests
    PRIVATE
        "${PROJECT_SOURCE_DIR}/pash/console/src"
        # The console tests' fake terminal and the core tests' temporary directories are shared with the shell suite.
        "${CMAKE_CURRENT_SOURCE_DIR}"
)
# pash-shell-internal provides everything but main() and links sdk, core, console and algo transitively.
target_link_libraries(
    pash-unit-tests
    PRIVATE
        pash-shell-internal
        doctest::doctest_with_main
)
if(PASH_PLATFORM_WINDOWS)
    # Windows has no RPATH: run next to the DLLs.
    set_target_properties(pash-unit-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PASH_OUTPUT_BINDIR}$<0:>")
    # MSVC's <string_view> stream inserter requires <ostream> to be included before it.
    target_compile_options(pash-unit-tests PRIVATE /FIostream)
endif()
# One CTest test per test file, all running the same binary: unit-<suite>-<file>, the file name without
# its Test prefix in kebab case (console/TestKeyDecoder.cpp is unit-console-key-decoder). doctest's
# --source-file keeps the file's own test cases; in its pattern, '?' matches the path separator, '/' or '\'.
foreach(source IN LISTS unit_test_sources)
    if(NOT source MATCHES "\\.cpp$")
        continue()
    endif()
    get_filename_component(file_name "${source}" NAME)
    get_filename_component(suite_dir "${source}" DIRECTORY)
    get_filename_component(suite "${suite_dir}" NAME)
    get_filename_component(stem "${source}" NAME_WE)
    string(REGEX REPLACE "^Test" "" stem "${stem}")
    string(REGEX REPLACE "([a-z0-9])([A-Z])" "\\1-\\2" stem "${stem}")
    string(TOLOWER "${stem}" stem)
    set(test_name "unit-${suite}-${stem}")
    add_test(NAME "${test_name}" COMMAND pash-unit-tests "--source-file=*${suite}?${file_name}")
    # A pattern that matches no test case would pass without running anything: fail instead.
    set_tests_properties("${test_name}" PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()

# ---------- console demo
# An interactive program to try the console by hand on each platform. Built, never installed.
add_executable(pash-console-demo demo/ConsoleDemo.cpp)
pash_configure_target(pash-console-demo)
target_link_libraries(pash-console-demo PRIVATE pash::console pash::algo)
if(PASH_PLATFORM_WINDOWS)
    set_target_properties(pash-console-demo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PASH_OUTPUT_BINDIR}$<0:>")
endif()

# ---------- test plugins
add_test(NAME plugin-includes COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/PluginIncludes.cmake")

# Built into their own directory, so they are never mistaken for bundled plugins, and never installed.
set(PASH_TEST_PLUGIN_DIR "${CMAKE_CURRENT_BINARY_DIR}/plugins")

foreach(plugin good vault throws bad-register bad-spec shadow api-mismatch abi-mismatch)
    pash_add_plugin(
        "test-${plugin}"
        SOURCES "plugins/${plugin}.cpp"
        OUTPUT_DIRECTORY "${PASH_TEST_PLUGIN_DIR}"
    )
endforeach()

# The REPL tests load the real test-vault plugin in-process, through the shell's plugin manager, and the command
# tests the bundled plugins they test.
target_compile_definitions(
    pash-unit-tests
    PRIVATE
        "PASH_TEST_PLUGIN_DIR=\"${PASH_TEST_PLUGIN_DIR}\""
        "PASH_BUNDLED_PLUGIN_DIR=\"${PASH_OUTPUT_PLUGINDIR}\""
)
add_dependencies(pash-unit-tests pash-plugin-test-vault)
foreach(plugin IN LISTS tested_plugins)
    add_dependencies(pash-unit-tests "pash-plugin-${plugin}")
endforeach()

# A shared library with the right suffix but no PashPlugin entry point.
add_library(pash-test-not-a-plugin MODULE plugins/not-a-plugin.cpp)
pash_configure_target(pash-test-not-a-plugin)
set_target_properties(
    pash-test-not-a-plugin
    PROPERTIES
        OUTPUT_NAME "test-not-a-plugin"
        PREFIX ""
        SUFFIX "${PASH_PLUGIN_SUFFIX}"
        LIBRARY_OUTPUT_DIRECTORY "${PASH_TEST_PLUGIN_DIR}$<0:>"
)

# ---------- integration tests: run the real pash executable
set(pash_case_runner "${CMAKE_CURRENT_SOURCE_DIR}/integration/RunCase.cmake")

# Every case gets its own empty PASH_HOME under the build tree (see integration/RunCase.cmake).
set(PASH_TEST_HOMES "${CMAKE_CURRENT_BINARY_DIR}/homes")

# pash_add_cli_test(<name> ARGS ... EXPECT_CODE <n> [EXPECT_STDOUT <regex>] [EXPECT_STDERR <regex>]
#                   [REJECT_STDOUT <regex>] [REJECT_STDERR <regex>] [STDIN <text>] [CONFIG <text>]
#                   [WITH_TEST_PLUGINS])
# In STDIN and CONFIG, "\\n" stands for a line break.
function(pash_add_cli_test name)
    cmake_parse_arguments(
        PARSE_ARGV 1 arg "WITH_TEST_PLUGINS"
        "EXPECT_CODE;EXPECT_STDOUT;EXPECT_STDERR;REJECT_STDOUT;REJECT_STDERR;STDIN;CONFIG" "ARGS"
    )
    set(args ${arg_ARGS})
    if(arg_WITH_TEST_PLUGINS)
        list(PREPEND args --plugin-dir "${PASH_TEST_PLUGIN_DIR}")
    endif()
    string(REPLACE ";" "|" packed_args "${args}")
    add_test(
        NAME "cli-${name}"
        COMMAND
            "${CMAKE_COMMAND}"
            "-DPASH=$<TARGET_FILE:pash>"
            "-DARGS=${packed_args}"
            "-DHOME_DIR=${PASH_TEST_HOMES}/${name}"
            "-DEXPECT_CODE=${arg_EXPECT_CODE}"
            "-DEXPECT_STDOUT=${arg_EXPECT_STDOUT}"
            "-DEXPECT_STDERR=${arg_EXPECT_STDERR}"
            "-DREJECT_STDOUT=${arg_REJECT_STDOUT}"
            "-DREJECT_STDERR=${arg_REJECT_STDERR}"
            "-DSTDIN=${arg_STDIN}"
            "-DCONFIG=${arg_CONFIG}"
            -P "${pash_case_runner}"
    )
endfunction()

# Global options and the built-ins
pash_add_cli_test(version-flag ARGS -V EXPECT_CODE 0 EXPECT_STDOUT "^pash ${PROJECT_VERSION}")
pash_add_cli_test(version-command ARGS version EXPECT_CODE 0 EXPECT_STDOUT "SDK API ${PASH_SDK_API_MAJOR}\\.${PASH_SDK_API_MINOR}")
pash_add_cli_test(global-help ARGS --help EXPECT_CODE 0 EXPECT_STDOUT "--no-plugins" REJECT_STDOUT "Excludes")
pash_add_cli_test(no-command ARGS EXPECT_CODE 2 EXPECT_STDERR "no command given")
pash_add_cli_test(unknown-option ARGS --bogus EXPECT_CODE 2 EXPECT_STDERR "unknown option '--bogus'")
pash_add_cli_test(unknown-command ARGS helo EXPECT_CODE 2 EXPECT_STDERR "did you mean 'help'")
pash_add_cli_test(help-lists-builtins ARGS help EXPECT_CODE 0 EXPECT_STDOUT "plugins" REJECT_STDOUT "List plugins")
# Names marked by symbols without color, and only colored with it
pash_add_cli_test(help-marks-without-color ARGS help EXPECT_CODE 0 EXPECT_STDOUT "\\(exit\\)")
pash_add_cli_test(help-color-without-symbols ARGS --color always help EXPECT_CODE 0 EXPECT_STDOUT "not available here"
                  REJECT_STDOUT "\\(exit\\)")
pash_add_cli_test(help-of-unknown ARGS help nope EXPECT_CODE 2 EXPECT_STDERR "unknown command 'nope'")

# Author and copyright: beside the version, never in the help
set(pash_copyright_line "^pash ${PROJECT_VERSION} Copyright \\(C\\) ${PASH_COPYRIGHT_YEAR} ${PASH_AUTHOR}$")
pash_add_cli_test(version-flag-copyright ARGS -V EXPECT_CODE 0 EXPECT_STDOUT "${pash_copyright_line}")
pash_add_cli_test(version-command-copyright ARGS version EXPECT_CODE 0 EXPECT_STDOUT "${pash_copyright_line}")
pash_add_cli_test(global-help-no-copyright ARGS --help EXPECT_CODE 0 REJECT_STDOUT "Copyright")
pash_add_cli_test(help-no-copyright ARGS help EXPECT_CODE 0 REJECT_STDOUT "Copyright")

# Colors: forced on into a pipe, forced off, and a bad value
pash_add_cli_test(color-always ARGS --color always helo EXPECT_CODE 2 EXPECT_STDERR "\\[[0-9]+m")
pash_add_cli_test(color-never ARGS --color never helo EXPECT_CODE 2 EXPECT_STDERR "unknown command"
                  REJECT_STDERR "\\[[0-9]+m")
pash_add_cli_test(color-auto-pipe ARGS helo EXPECT_CODE 2 EXPECT_STDERR "unknown command" REJECT_STDERR "\\[[0-9]+m")
pash_add_cli_test(color-bogus ARGS --color bogus help EXPECT_CODE 2 EXPECT_STDERR "--color")

# Bundled plugins: found through PASH_REL_PLUGIN_DIR and the RPATHs of the staged tree
if(TARGET pash-plugin-git)
    pash_add_cli_test(bundled-plugin-listed ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "loaded +git")
    # git needs a profile: without one, it fails before any git code runs.
    pash_add_cli_test(access-gate-profile ARGS git status EXPECT_CODE 1 EXPECT_STDERR "no profile found")
    # Only pash's own subcommands of git exist: nothing is passed through to git, and the parser stops it all.
    pash_add_cli_test(git-unknown-option ARGS git -C x status EXPECT_CODE 2 EXPECT_STDERR "not expected: -C x"
                      REJECT_STDERR "no profile found")
    # git clone makes a profile, so it needs none.
    pash_add_cli_test(git-clone-needs-no-profile ARGS git clone /nonexistent/remote.git EXPECT_CODE 1
                      EXPECT_STDERR "pash: git: " REJECT_STDERR "no profile found")
    pash_add_cli_test(git-unknown-subcommand ARGS git push EXPECT_CODE 2
                      EXPECT_STDERR "'push' is not a subcommand: choose init, clone, remote, status, log, commit, sync or merge")
endif()
pash_add_cli_test(safe-mode ARGS --no-plugins git EXPECT_CODE 2 EXPECT_STDERR "unknown command")

# Dispatch through a plugin
pash_add_cli_test(echo ARGS test-echo hello world EXPECT_CODE 0 EXPECT_STDOUT "^hello world$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-option ARGS test-echo --upper hi EXPECT_CODE 0 EXPECT_STDOUT "^HI$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-alias ARGS te hi EXPECT_CODE 0 EXPECT_STDOUT "^hi$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-usage-error ARGS test-echo --bogus EXPECT_CODE 2 EXPECT_STDERR "pash: test-echo: " WITH_TEST_PLUGINS)
pash_add_cli_test(echo-help ARGS test-echo --help EXPECT_CODE 0 EXPECT_STDOUT "pash test-echo" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-help-command ARGS help test-echo EXPECT_CODE 0 EXPECT_STDOUT "Aliases: te" WITH_TEST_PLUGINS)
pash_add_cli_test(access-raised-after-parse ARGS test-echo --write hi EXPECT_CODE 1 EXPECT_STDERR "no profile found"
                  REJECT_STDOUT "hi" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-repeat ARGS test-echo -n 2 hi EXPECT_CODE 0 EXPECT_STDOUT "^hi hi$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-repeat-range ARGS test-echo -n 0 hi EXPECT_CODE 2 EXPECT_STDERR "not between 1 and 9"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(echo-repeat-not-integer ARGS test-echo --repeat=x hi EXPECT_CODE 2 EXPECT_STDERR "is not an integer"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(echo-help-default ARGS test-echo --help EXPECT_CODE 0 EXPECT_STDOUT "--repeat N.*\\[1\\]"
                  WITH_TEST_PLUGINS)

# Subcommands
pash_add_cli_test(kv-get ARGS test-kv get a EXPECT_CODE 0 EXPECT_STDOUT "^get a$" WITH_TEST_PLUGINS)
pash_add_cli_test(kv-set ARGS test-kv set -f a b EXPECT_CODE 0 EXPECT_STDOUT "^set a=b \\(forced\\)$" WITH_TEST_PLUGINS)
pash_add_cli_test(kv-missing-subcommand ARGS test-kv EXPECT_CODE 2 EXPECT_STDERR "pash: test-kv: .*subcommand"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(kv-missing-positional ARGS test-kv set a EXPECT_CODE 2 EXPECT_STDERR "pash: test-kv: " WITH_TEST_PLUGINS)
pash_add_cli_test(kv-sub-help ARGS test-kv set --help EXPECT_CODE 0 EXPECT_STDOUT "pash test-kv set" WITH_TEST_PLUGINS)
pash_add_cli_test(kv-help-command ARGS help test-kv EXPECT_CODE 0 EXPECT_STDOUT "^  get" WITH_TEST_PLUGINS)

# Programs run through Services::RunProcess(), never through a shell
pash_add_cli_test(run-missing ARGS test-run pash-no-such-program-anywhere EXPECT_CODE 1
                  EXPECT_STDERR "pash: test-run: cannot run 'pash-no-such-program-anywhere'" WITH_TEST_PLUGINS)
pash_add_cli_test(run-relative ARGS test-run bin/tool EXPECT_CODE 1
                  EXPECT_STDERR "cannot run 'bin/tool': it is a relative path" WITH_TEST_PLUGINS)
if(PASH_PLATFORM_POSIX)
    pash_add_cli_test(run-capture ARGS test-run --capture printf "a b" EXPECT_CODE 0 EXPECT_STDOUT "^\\[a b\\]$"
                      WITH_TEST_PLUGINS)
    # The program's own output reaches pash's stdout; a ';' would split the CMake argument.
    pash_add_cli_test(run-exit-code ARGS test-run sh -c "echo out && exit 3" EXPECT_CODE 1 EXPECT_STDOUT "^out$"
                      WITH_TEST_PLUGINS)
endif()

# An invalid argument spec rejects only that command
pash_add_cli_test(bad-spec-rejected ARGS test-bad-spec EXPECT_CODE 2 EXPECT_STDERR "invalid argument spec"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(bad-spec-sibling-works ARGS test-fine EXPECT_CODE 0 EXPECT_STDOUT "^fine$" WITH_TEST_PLUGINS)
pash_add_cli_test(foreign-setting-rejected ARGS test-foreign-setting EXPECT_CODE 2
                  EXPECT_STDERR "declares the setting 'cat.results', which does not start with its plugin's name"
                  WITH_TEST_PLUGINS)

# Exceptions across the library boundary (ARCHITECTURE.md §9.6)
pash_add_cli_test(typed-core-error ARGS test-throw-core EXPECT_CODE 1 EXPECT_STDERR "no such entry '/missing'"
                  REJECT_STDERR "internal error" WITH_TEST_PLUGINS)
pash_add_cli_test(typed-core-busy ARGS test-throw-busy EXPECT_CODE 5 EXPECT_STDERR "in use by another pash process"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(typed-core-auth ARGS test-throw-auth EXPECT_CODE 3 EXPECT_STDERR "wrong password" WITH_TEST_PLUGINS)
pash_add_cli_test(typed-sdk-error ARGS test-throw-sdk EXPECT_CODE 5 EXPECT_STDERR "hint: try again later"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(untyped-error ARGS test-throw-std EXPECT_CODE 1 EXPECT_STDERR "internal error in plugin 'test-throws'"
                  WITH_TEST_PLUGINS)

# Plugin loading failures are warnings, never fatal (ARCHITECTURE.md §9.7). `pash plugins` prints the reason indented
# on its own line below the status and name, and the reasons of the test plugins differ, so the reason alone names one.
pash_add_cli_test(api-mismatch-rejected ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "rejected +test-api-mismatch"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(abi-mismatch-rejected ARGS plugins EXPECT_CODE 0
                  EXPECT_STDOUT "^ +built with a different compiler" WITH_TEST_PLUGINS)
pash_add_cli_test(not-a-plugin ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "^ +not a pash plugin"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(bad-register-isolated ARGS plugins EXPECT_CODE 0
                  EXPECT_STDOUT "^ +failed to register its commands: deliberate failure" WITH_TEST_PLUGINS)
pash_add_cli_test(bad-register-rolled-back ARGS test-half-registered EXPECT_CODE 2 EXPECT_STDERR "unknown command"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(builtins-not-shadowed ARGS help EXPECT_CODE 0 EXPECT_STDOUT "^Usage: pash \\[OPTIONS\\] COMMAND"
                  EXPECT_STDERR "command 'help' is already registered by 'builtins'" WITH_TEST_PLUGINS)

# The session pipeline: profiles, access levels and modes (ARCHITECTURE.md §5)
pash_add_cli_test(profile-needed ARGS test-profile EXPECT_CODE 1 EXPECT_STDERR "no profile found"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(profile-unknown ARGS -u nobody test-profile EXPECT_CODE 1 EXPECT_STDERR "no profile named 'nobody'"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(profile-invalid ARGS -u "bad name" test-profile EXPECT_CODE 1 EXPECT_STDERR "invalid profile name"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(repl-only-in-one-shot ARGS test-repl EXPECT_CODE 2
                  EXPECT_STDERR "only available in the interactive shell" WITH_TEST_PLUGINS)
pash_add_cli_test(repl-only-help-works ARGS test-repl --help EXPECT_CODE 0 EXPECT_STDOUT "pash test-repl"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(interactive-needs-terminal ARGS test-nested /x EXPECT_CODE 4 EXPECT_STDERR "needs a terminal"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(destructive-with-yes ARGS -y test-confirm EXPECT_CODE 0 EXPECT_STDOUT "^confirmed$"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(confirm-with-yes ARGS --yes test-ask EXPECT_CODE 0 EXPECT_STDOUT "^yes$" WITH_TEST_PLUGINS)
pash_add_cli_test(clipboard-unavailable ARGS test-copy x EXPECT_CODE 1 EXPECT_STDERR "no clipboard" WITH_TEST_PLUGINS)
# Tests never touch the real clipboard: the case runner sets PASH_CLIPBOARD=none.
pash_add_cli_test(clip-unavailable ARGS clip x EXPECT_CODE 1 EXPECT_STDERR "^hint: PASH_CLIPBOARD is 'none'$")
# The clipboard-clearing helper refuses anything but a well-formed request, and is only itself alone on the line.
pash_add_cli_test(clear-helper-garbage ARGS --internal-clear-clipboard STDIN "not a request" EXPECT_CODE 2)
# A well-formed request is accepted. Its backend does not exist, so the helper touches no clipboard at all.
string(REPEAT "a" 64 hex_key)
string(REPEAT "b" 64 hex_digest)
pash_add_cli_test(clear-helper-accepts ARGS --internal-clear-clipboard EXPECT_CODE 0
                  STDIN "pash-clear-clipboard 1\\nno-such-clipboard\\n1\\n${hex_key}\\n${hex_digest}\\n")
pash_add_cli_test(clear-helper-not-an-option ARGS --internal-clear-clipboard help EXPECT_CODE 2
                  EXPECT_STDERR "unknown option")

# Global options for passwords and the data home
pash_add_cli_test(password-sources-exclusive ARGS --password-stdin --password-fd 3 help EXPECT_CODE 2
                  EXPECT_STDERR "excludes")
pash_add_cli_test(password-fd-negative ARGS --password-fd -1 help EXPECT_CODE 2 EXPECT_STDERR "password-fd")
pash_add_cli_test(home-from-environment ARGS -v help EXPECT_CODE 0 EXPECT_STDERR "data home: .*\\(PASH_HOME\\)")
pash_add_cli_test(home-from-option ARGS -v --home "${PASH_TEST_HOMES}/elsewhere" help EXPECT_CODE 0
                  EXPECT_STDERR "data home: .*elsewhere \\(--home\\)")

# Configuration selection and settings
pash_add_cli_test(config-missing-argument ARGS --config EXPECT_CODE 2 EXPECT_STDERR "--config")
pash_add_cli_test(config-warning ARGS help EXPECT_CODE 0 CONFIG "colour = never"
                  EXPECT_STDERR ".pash.conf:1: unknown key 'colour'")
pash_add_cli_test(config-warning-quiet ARGS -q help EXPECT_CODE 0 CONFIG "colour = never" REJECT_STDERR "colour")
pash_add_cli_test(config-color ARGS helo EXPECT_CODE 2 CONFIG "color = always" EXPECT_STDERR "\\[[0-9]+m")
pash_add_cli_test(config-color-overridden ARGS --color never helo EXPECT_CODE 2 CONFIG "color = always"
                  EXPECT_STDERR "unknown command" REJECT_STDERR "\\[[0-9]+m")
pash_add_cli_test(config-disabled-plugin ARGS plugins EXPECT_CODE 0 CONFIG "disabled-plugins = test-good, nope"
                  EXPECT_STDOUT "^disabled +test-good " REJECT_STDERR "'test-good'" WITH_TEST_PLUGINS)
pash_add_cli_test(config-disabled-plugin-gone ARGS test-echo hi EXPECT_CODE 2 CONFIG "disabled-plugins = test-good"
                  EXPECT_STDERR "unknown command" WITH_TEST_PLUGINS)
# The config command
pash_add_cli_test(config-home ARGS --home "${PASH_TEST_HOMES}/chosen" config --home EXPECT_CODE 0
                  CONFIG "default-home = other" EXPECT_STDOUT "chosen$")
pash_add_cli_test(config-get ARGS config auto-lock EXPECT_CODE 0 CONFIG "auto-lock = 7" EXPECT_STDOUT "^7$")
pash_add_cli_test(config-get-default ARGS config clipboard-clear EXPECT_CODE 0 EXPECT_STDOUT "^30$")
pash_add_cli_test(config-list ARGS config EXPECT_CODE 0 CONFIG "color = never"
                  EXPECT_STDOUT "^color +never$" REJECT_STDOUT "\\[[0-9]+m")
pash_add_cli_test(config-bad-value ARGS config color sometimes EXPECT_CODE 2
                  EXPECT_STDERR "pash: config: color must be auto, always or never")
pash_add_cli_test(config-unknown-key ARGS config colour never EXPECT_CODE 2
                  EXPECT_STDERR "pash: config: 'colour' is not a valid KEY$" REJECT_STDERR "auto-lock")
pash_add_cli_test(config-keys ARGS config --keys EXPECT_CODE 0 EXPECT_STDOUT "^auto-lock = 10$")
pash_add_cli_test(config-help-brief ARGS config --help EXPECT_CODE 0 EXPECT_STDOUT "--keys" REJECT_STDOUT "auto-lock")
# Plugins are never loaded from inside the vault directory, which may be synced from a git remote.
pash_add_cli_test(plugin-dir-inside-vault ARGS --plugin-dir "${PASH_TEST_HOMES}/plugin-dir-inside-vault/vault/x" help
                  EXPECT_CODE 0 EXPECT_STDERR "not loading plugins from .*inside the vault directory")

# The life of a vault: profiles and every access level, end to end (one-shot; the REPL is tested in-process)
add_test(
    NAME cli-vault-lifecycle
    COMMAND
        "${CMAKE_COMMAND}"
        "-DPASH=$<TARGET_FILE:pash>"
        "-DPLUGINS=${PASH_TEST_PLUGIN_DIR}"
        "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/vault-lifecycle"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/VaultCase.cmake"
)

# The basic commands end to end, with the bundled plugins
set(commands_case_plugins cat echo edit find generate ls mkdir mv rm touch tree)
set(commands_case_ready TRUE)
foreach(plugin IN LISTS commands_case_plugins)
    if(NOT TARGET "pash-plugin-${plugin}")
        set(commands_case_ready FALSE)
    endif()
endforeach()
if(commands_case_ready)
    add_test(
        NAME cli-commands
        COMMAND
            "${CMAKE_COMMAND}"
            "-DPASH=$<TARGET_FILE:pash>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/commands"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/CommandsCase.cmake"
    )
endif()

# Two devices sharing a vault through a bare git repository, end to end: only where git is installed
find_package(Git QUIET)
if(GIT_FOUND AND commands_case_ready AND TARGET pash-plugin-git)
    add_test(
        NAME cli-git
        COMMAND
            "${CMAKE_COMMAND}"
            "-DPASH=$<TARGET_FILE:pash>"
            "-DGIT=${GIT_EXECUTABLE}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/git"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/GitCase.cmake"
    )
endif()

# Trust check: a world-writable copy of a good plugin is never opened (POSIX only)
if(PASH_PLATFORM_POSIX)
    add_test(
        NAME cli-untrusted-plugin
        COMMAND
            "${CMAKE_COMMAND}"
            "-DPASH=$<TARGET_FILE:pash>"
            "-DPLUGIN=$<TARGET_FILE:pash-plugin-test-good>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/untrusted"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/UntrustedCase.cmake"
    )
endif()

# ---------- embedded metadata on all installed first-party targets
if(PASH_PLATFORM_WINDOWS)
    add_executable(pash-test-metadata WindowsMetadata.cpp)
    target_link_libraries(pash-test-metadata PRIVATE version shell32 user32)
    if(MINGW)
        target_link_options(pash-test-metadata PRIVATE -municode)
    endif()
endif()
get_property(metadata_targets GLOBAL PROPERTY PASH_METADATA_TARGETS)
set(copyright "Copyright (C) ${PASH_COPYRIGHT_YEAR} ${PASH_AUTHOR}")
foreach(target IN LISTS metadata_targets)
    if(PASH_PLATFORM_WINDOWS)
        add_test(NAME metadata-${target} COMMAND pash-test-metadata "$<TARGET_FILE:${target}>" "${target}"
                 "$<CONFIG>" "${PROJECT_NAME}" "${PROJECT_VERSION}" "${PASH_COMPANY}"
                 "${PASH_AUTHOR}" "${copyright}" "${PROJECT_HOMEPAGE_URL}")
    else()
        add_test(NAME metadata-${target} COMMAND "${CMAKE_COMMAND}"
                 "-Dbinary=$<TARGET_FILE:${target}>" "-Dtarget=${target}" "-Dconfig=$<CONFIG>"
                 "-Dproduct=${PROJECT_NAME}" "-Dversion=${PROJECT_VERSION}" "-Dcopyright=${copyright}"
                 "-Dcompany=${PASH_COMPANY}" "-Dauthor=${PASH_AUTHOR}"
                 "-Dhomepage=${PROJECT_HOMEPAGE_URL}" "-Dstrip=${CMAKE_STRIP}" "-Dreadelf=${CMAKE_READELF}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/BinaryMetadata.cmake")
    endif()
endforeach()

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME shell-completion COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/integration/completion.py" "$<TARGET_FILE:pash>")
endif()
