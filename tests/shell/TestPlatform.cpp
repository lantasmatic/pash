#include "platform/Platform.h"

#include "console/FakeTerminal.h"
#include "core/TempDir.h"

#include <pash/core/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

#if defined(PASH_PLATFORM_POSIX)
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
#if defined(PASH_PLATFORM_POSIX)
    struct stat info = {};
    REQUIRE(stat((dir / "private").c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
#endif
}

TEST_CASE("HostName does not throw")
{
    CHECK_NOTHROW((void)platform::HostName());
}

#if defined(PASH_PLATFORM_POSIX)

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
