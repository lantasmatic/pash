# Unit and integration tests (ARCHITECTURE.md §13). Enabled with -DPASH_BUILD_TESTS=ON.
#
# doctest is fetched on demand, like in cloader, so the first configure needs a network connection.
include(FetchContent)

set(DOCTEST_NO_INSTALL ON)
set(DOCTEST_WITH_TESTS OFF)
FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest
    GIT_TAG v2.5.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(doctest)

# ---------- unit tests
# One binary for every suite directory. Sources are globbed (CONFIGURE_DEPENDS re-checks the glob on
# every build, so new test files are picked up). tests/plugins/ holds separate libraries, below.
set(unit_test_suites algo console core sdk)
set(unit_test_patterns)
foreach(suite IN LISTS unit_test_suites)
    list(APPEND unit_test_patterns "${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.cpp")
endforeach()
file(GLOB unit_test_sources CONFIGURE_DEPENDS ${unit_test_patterns})

add_executable(pash-unit-tests ${unit_test_sources})
pash_configure_target(pash-unit-tests)
target_link_libraries(
    pash-unit-tests
    PRIVATE
        pash::algo
        pash::sdk
        doctest::doctest_with_main
)
if(PASH_PLATFORM_WINDOWS)
    # Windows has no RPATH: run next to the DLLs.
    set_target_properties(pash-unit-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PASH_OUTPUT_BINDIR}$<0:>")
    # MSVC's <string_view> stream inserter requires <ostream> to be included before it.
    target_compile_options(pash-unit-tests PRIVATE /FIostream)
endif()
add_test(NAME unit COMMAND pash-unit-tests)

# ---------- test plugins
# Built into their own directory, so they are never mistaken for bundled plugins, and never installed.
set(PASH_TEST_PLUGIN_DIR "${CMAKE_CURRENT_BINARY_DIR}/plugins")

foreach(plugin good throws bad-register shadow api-mismatch abi-mismatch)
    pash_add_plugin(
        "test-${plugin}"
        SOURCES "plugins/${plugin}.cpp"
        OUTPUT_DIRECTORY "${PASH_TEST_PLUGIN_DIR}"
    )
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

# pash_add_cli_test(<name> ARGS ... EXPECT_CODE <n> [EXPECT_STDOUT <regex>] [EXPECT_STDERR <regex>]
#                   [REJECT_STDERR <regex>] [WITH_TEST_PLUGINS])
function(pash_add_cli_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "WITH_TEST_PLUGINS" "EXPECT_CODE;EXPECT_STDOUT;EXPECT_STDERR;REJECT_STDERR"
                          "ARGS")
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
            "-DEXPECT_CODE=${arg_EXPECT_CODE}"
            "-DEXPECT_STDOUT=${arg_EXPECT_STDOUT}"
            "-DEXPECT_STDERR=${arg_EXPECT_STDERR}"
            "-DREJECT_STDERR=${arg_REJECT_STDERR}"
            -P "${pash_case_runner}"
    )
endfunction()

# Global options and the built-ins
pash_add_cli_test(version-flag ARGS -V EXPECT_CODE 0 EXPECT_STDOUT "^pash ${PROJECT_VERSION}")
pash_add_cli_test(version-command ARGS version EXPECT_CODE 0 EXPECT_STDOUT "SDK API ${PASH_SDK_API_MAJOR}\\.${PASH_SDK_API_MINOR}")
pash_add_cli_test(global-help ARGS --help EXPECT_CODE 0 EXPECT_STDOUT "--no-plugins")
pash_add_cli_test(no-command ARGS EXPECT_CODE 2 EXPECT_STDERR "no command given")
pash_add_cli_test(unknown-option ARGS --bogus EXPECT_CODE 2 EXPECT_STDERR "unknown option '--bogus'")
pash_add_cli_test(unknown-command ARGS helo EXPECT_CODE 2 EXPECT_STDERR "did you mean 'help'")
pash_add_cli_test(help-lists-builtins ARGS help EXPECT_CODE 0 EXPECT_STDOUT "plugins +List plugins")
pash_add_cli_test(help-of-unknown ARGS help nope EXPECT_CODE 2 EXPECT_STDERR "unknown command 'nope'")

# Bundled plugins: found through PASH_REL_PLUGIN_DIR and the RPATHs of the staged tree
if(TARGET pash-plugin-git)
    pash_add_cli_test(bundled-plugin-listed ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "loaded +git")
    pash_add_cli_test(access-gate-profile ARGS git status EXPECT_CODE 1 EXPECT_STDERR "needs 'profile' access")
endif()
pash_add_cli_test(safe-mode ARGS --no-plugins git EXPECT_CODE 2 EXPECT_STDERR "unknown command")

# Dispatch through a plugin
pash_add_cli_test(echo ARGS test-echo hello world EXPECT_CODE 0 EXPECT_STDOUT "^hello world$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-option ARGS test-echo --upper hi EXPECT_CODE 0 EXPECT_STDOUT "^HI$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-alias ARGS te hi EXPECT_CODE 0 EXPECT_STDOUT "^hi$" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-usage-error ARGS test-echo --bogus EXPECT_CODE 2 EXPECT_STDERR "pash: test-echo: " WITH_TEST_PLUGINS)
pash_add_cli_test(echo-help ARGS test-echo --help EXPECT_CODE 0 EXPECT_STDOUT "pash test-echo" WITH_TEST_PLUGINS)
pash_add_cli_test(echo-help-command ARGS help test-echo EXPECT_CODE 0 EXPECT_STDOUT "Aliases: te" WITH_TEST_PLUGINS)
pash_add_cli_test(access-raised-after-parse ARGS test-echo --write hi EXPECT_CODE 1 EXPECT_STDERR "needs 'write' access"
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

# Plugin loading failures are warnings, never fatal (ARCHITECTURE.md §9.7)
pash_add_cli_test(api-mismatch-rejected ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "rejected +test-api-mismatch"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(abi-mismatch-rejected ARGS plugins EXPECT_CODE 0
                  EXPECT_STDOUT "test-abi-mismatch.*different compiler" WITH_TEST_PLUGINS)
pash_add_cli_test(not-a-plugin ARGS plugins EXPECT_CODE 0 EXPECT_STDOUT "test-not-a-plugin.*not a pash plugin"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(bad-register-isolated ARGS plugins EXPECT_CODE 0
                  EXPECT_STDOUT "failed +test-bad-register.*failed to register" WITH_TEST_PLUGINS)
pash_add_cli_test(bad-register-rolled-back ARGS test-half-registered EXPECT_CODE 2 EXPECT_STDERR "unknown command"
                  WITH_TEST_PLUGINS)
pash_add_cli_test(builtins-not-shadowed ARGS help EXPECT_CODE 0 EXPECT_STDOUT "List commands"
                  EXPECT_STDERR "command 'help' is already registered by 'builtins'" WITH_TEST_PLUGINS)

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
