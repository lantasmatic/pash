#include "platform/Platform.h"

#include "console/FakeTerminal.h"
#include "core/TempDir.h"

#include <pash/core/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <string>

#ifdef PASH_PLATFORM_POSIX
#include <csignal>
#include <cstdlib>
#include <fstream>

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace pash;
using namespace pash::shell;
using pash::console::test::StringSecret;

TEST_CASE("Spawn reports a program that does not exist")
{
    platform::SpawnSpec spec;
    spec.argv = { "pash-no-such-program-anywhere" };
    CHECK_THROWS_AS(platform::Spawn(spec), core::IoError);
}

TEST_CASE("Spawn rejects an empty command and connecting both input and output")
{
    platform::SpawnSpec empty;
    CHECK_THROWS_AS(platform::Spawn(empty), std::invalid_argument);

    StringSecret sink;
    platform::SpawnSpec both;
    both.argv = { "x" };
    both.input = "in";
    both.output = &sink;
    CHECK_THROWS_AS(platform::Spawn(both), std::invalid_argument);
}

TEST_CASE("CreatePrivateDirectory creates once, then reports that it exists")
{
    tests::TempDir dir;
    CHECK(platform::CreatePrivateDirectory(dir / "private"));
    CHECK_FALSE(platform::CreatePrivateDirectory(dir / "private"));
    CHECK_THROWS_AS(platform::CreatePrivateDirectory(dir / "missing" / "child"), core::IoError);
#ifdef PASH_PLATFORM_POSIX
    struct stat info = {};
    REQUIRE(stat((dir / "private").c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
#endif
}

TEST_CASE("HostName does not throw")
{
    CHECK_NOTHROW((void)platform::HostName());
}

#ifdef PASH_PLATFORM_POSIX

TEST_CASE("Spawn captures stdout and returns the exit status")
{
    StringSecret sink;
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "printf 'hello world'; exit 3" };
    spec.output = &sink;
    const platform::SpawnResult result = platform::Spawn(spec);
    CHECK(result.exitCode == 3);
    CHECK(sink.value == "hello world");
    CHECK_FALSE(result.outputTruncated);
}

TEST_CASE("Spawn passes argv as it is, without a shell")
{
    StringSecret sink;
    platform::SpawnSpec spec;
    spec.argv = { "printf", "%s|", "a b", "$HOME", "'q'" };
    spec.output = &sink;
    CHECK(platform::Spawn(spec).exitCode == 0);
    CHECK(sink.value == "a b|$HOME|'q'|");
}

TEST_CASE("Spawn adds environment variables")
{
    StringSecret sink;
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "printf '%s' \"$PASH_PROFILE\"" };
    spec.environment = { { "PASH_PROFILE", "alice" } };
    spec.output = &sink;
    CHECK(platform::Spawn(spec).exitCode == 0);
    CHECK(sink.value == "alice");
}

TEST_CASE("Spawn writes input to stdin, and stdin is otherwise empty")
{
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "read line; test \"$line\" = 'secret text'" };
    spec.input = "secret text\n";
    CHECK(platform::Spawn(spec).exitCode == 0);

    StringSecret sink;
    platform::SpawnSpec none;
    none.argv = { "sh", "-c", "cat; printf end" };
    none.output = &sink;
    CHECK(platform::Spawn(none).exitCode == 0);
    CHECK(sink.value == "end");
}

TEST_CASE("Spawn survives a child that stops reading its input")
{
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "exit 0" };
    const std::string big(1 << 20, 'x'); // larger than a pipe buffer
    spec.input = big;
    CHECK(platform::Spawn(spec).exitCode == 0);
}

TEST_CASE("Spawn caps captured output")
{
    StringSecret sink;
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "printf 0123456789" };
    spec.output = &sink;
    spec.maxOutput = 4;
    const platform::SpawnResult result = platform::Spawn(spec);
    CHECK(result.outputTruncated);
    CHECK(sink.value == "0123");
}

TEST_CASE("Spawn reports a child killed by a signal as 128 + the signal")
{
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "kill -TERM $$" };
    CHECK(platform::Spawn(spec).exitCode == 128 + 15);
}

namespace
{

/**
 * @brief Gives a signal the disposition a test needs, and puts the old one back.
 */
class SignalDisposition
{
public:
    SignalDisposition(int signal, void (*handler)(int)) : _signal(signal)
    {
        struct sigaction action = {};
        action.sa_handler = handler;
        sigemptyset(&action.sa_mask);
        REQUIRE(sigaction(signal, &action, &_previous) == 0);
    }

    SignalDisposition(const SignalDisposition&) = delete;
    SignalDisposition& operator=(const SignalDisposition&) = delete;

    ~SignalDisposition()
    {
        sigaction(_signal, &_previous, nullptr);
    }

private:
    int _signal;
    struct sigaction _previous = {};
};

void (*CurrentHandler(int signal))(int)
{
    struct sigaction current = {};
    sigaction(signal, nullptr, &current);
    return current.sa_handler;
}

/**
 * @brief Sets an environment variable of the test process, and puts the old value back.
 */
class ScopedVariable
{
public:
    ScopedVariable(const char* name, const char* value) : _name(name)
    {
        if (const char* old = std::getenv(name))
        {
            _previous = old;
        }
        if (value)
        {
            setenv(name, value, 1);
        }
        else
        {
            unsetenv(name);
        }
    }

    ScopedVariable(const ScopedVariable&) = delete;
    ScopedVariable& operator=(const ScopedVariable&) = delete;

    ~ScopedVariable()
    {
        if (_previous)
        {
            setenv(_name.c_str(), _previous->c_str(), 1);
        }
        else
        {
            unsetenv(_name.c_str());
        }
    }

private:
    std::string _name;
    std::optional<std::string> _previous;
};

} // namespace

TEST_CASE("Spawn removes environment variables, and sets those it is given after")
{
    const ScopedVariable gone("PASH_TEST_GONE", "here");
    const ScopedVariable reset("PASH_TEST_RESET", "old");
    StringSecret sink;
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "printf '%s|%s' \"${PASH_TEST_GONE-unset}\" \"$PASH_TEST_RESET\"" };
    spec.unsetEnvironment = { "PASH_TEST_GONE", "PASH_TEST_RESET" };
    spec.environment = { { "PASH_TEST_RESET", "new" } };
    spec.output = &sink;
    CHECK(platform::Spawn(spec).exitCode == 0);
    CHECK(sink.value == "unset|new");
}

TEST_CASE("Spawn never looks for a program in the current directory")
{
    tests::TempDir dir;
    {
        std::ofstream(dir / "pash-test-here") << "#!/bin/sh\nexit 0\n";
    }
    REQUIRE(chmod((dir / "pash-test-here").c_str(), 0700) == 0);

    struct WorkIn
    {
        std::filesystem::path before = std::filesystem::current_path();

        explicit WorkIn(const std::filesystem::path& directory)
        {
            std::filesystem::current_path(directory);
        }

        ~WorkIn()
        {
            std::filesystem::current_path(before);
        }
    } const here(dir.Path());

    // Empty and relative entries of PATH both mean the current directory to execvp().
    const char* path = std::getenv("PATH");
    const ScopedVariable searched("PATH", (std::string(":.:") + (path ? path : "/usr/bin:/bin")).c_str());
    platform::SpawnSpec spec;
    spec.argv = { "pash-test-here" };
    CHECK_THROWS_AS(platform::Spawn(spec), core::IoError);
    CHECK_FALSE(platform::FindProgram("pash-test-here"));

    spec.argv = { "./pash-test-here" }; // asked for by its path, it runs
    CHECK(platform::Spawn(spec).exitCode == 0);
}

TEST_CASE("Spawn in the foreground survives Ctrl-C, which the child gets")
{
    const SignalDisposition defaultInterrupt(SIGINT, SIG_DFL);

    SUBCASE("a Ctrl-C for pash is only noted")
    {
        platform::SpawnSpec spec;
        spec.argv = { "sh", "-c", "kill -INT $PPID; exit 7" };
        spec.foreground = true;
        const platform::SpawnResult result = platform::Spawn(spec);
        CHECK(result.exitCode == 7);
        CHECK(result.interrupted);
        CHECK(CurrentHandler(SIGINT) == SIG_DFL); // put back after the wait
    }
    SUBCASE("the child keeps the default handling")
    {
        platform::SpawnSpec spec;
        spec.argv = { "sh", "-c", "kill -INT $$; exit 0" };
        spec.foreground = true;
        const platform::SpawnResult result = platform::Spawn(spec);
        CHECK(result.exitCode == 128 + SIGINT);
        CHECK_FALSE(result.interrupted);
    }
    SUBCASE("without foreground, nothing is caught")
    {
        platform::SpawnSpec spec;
        spec.argv = { "sh", "-c", "exit 0" };
        CHECK_FALSE(platform::Spawn(spec).interrupted);
    }
}

TEST_CASE("Spawn in the foreground leaves an ignored Ctrl-C ignored, for the child too")
{
    const SignalDisposition ignored(SIGINT, SIG_IGN);
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "kill -INT $$; exit 5" };
    spec.foreground = true;
    const platform::SpawnResult result = platform::Spawn(spec);
    CHECK(result.exitCode == 5);
    CHECK(CurrentHandler(SIGINT) == SIG_IGN);
}

TEST_CASE("Spawn refuses a child both in the foreground and detached")
{
    platform::SpawnSpec spec;
    spec.argv = { "sh", "-c", "exit 0" };
    spec.foreground = true;
    spec.detached = true;
    CHECK_THROWS_AS(platform::Spawn(spec), std::invalid_argument);
}

TEST_CASE("ReadLineFromFd reads one line at a time and leaves the rest")
{
    int fds[2];
    REQUIRE(pipe(fds) == 0);
    const std::string text = "first\r\nsecond\n\nlast";
    REQUIRE(write(fds[1], text.data(), text.size()) == static_cast<ssize_t>(text.size()));
    close(fds[1]);

    StringSecret line;
    CHECK(platform::ReadLineFromFd(fds[0], line));
    CHECK(line.value == "first");
    CHECK(platform::ReadLineFromFd(fds[0], line));
    CHECK(line.value == "second");
    CHECK(platform::ReadLineFromFd(fds[0], line));
    CHECK(line.value.empty());
    CHECK(platform::ReadLineFromFd(fds[0], line));
    CHECK(line.value == "last");
    CHECK_FALSE(platform::ReadLineFromFd(fds[0], line));
    close(fds[0]);

    CHECK_THROWS_AS(platform::ReadLineFromFd(-1, line), core::IoError);
}

#endif // defined(PASH_PLATFORM_POSIX)
