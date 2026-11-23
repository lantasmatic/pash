#include "TempDir.h"

#include <pash/core/Error.h>
#include <pash/core/FileLock.h>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <thread>
#include <utility>

#ifdef PASH_PLATFORM_POSIX
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

using namespace pash;
using namespace std::chrono_literals;
using core::FileLock;
using core::LockMode;

TEST_CASE("shared locks coexist; an exclusive lock excludes everything")
{
    const tests::TempDir dir;
    const auto file = dir / "pash.lock";

    FileLock first = FileLock::Acquire(file, LockMode::Shared, 0ms);
    FileLock second = FileLock::Acquire(file, LockMode::Shared, 0ms);
    CHECK(first.Held());
    CHECK(second.Held());
    CHECK(first.Mode() == LockMode::Shared);
    CHECK(first.Path() == file);

    const auto start = std::chrono::steady_clock::now();
    CHECK_THROWS_AS((void)FileLock::Acquire(file, LockMode::Exclusive, 100ms), core::BusyError);
    CHECK(std::chrono::steady_clock::now() - start >= 100ms);

    first.Release();
    CHECK_FALSE(first.Held());
    CHECK(first.Path().empty());
    CHECK_THROWS_AS((void)FileLock::Acquire(file, LockMode::Exclusive, 0ms), core::BusyError);
    second.Release();

    FileLock exclusive = FileLock::Acquire(file, LockMode::Exclusive, 0ms);
    CHECK(exclusive.Mode() == LockMode::Exclusive);
    CHECK_THROWS_WITH_AS((void)FileLock::Acquire(file, LockMode::Shared, 0ms),
                         doctest::Contains("in use by another pash process"), core::BusyError);
    CHECK_THROWS_AS((void)FileLock::Acquire(file, LockMode::Exclusive, 0ms), core::BusyError);
}

TEST_CASE("locks are released by destruction and follow moves")
{
    const tests::TempDir dir;
    const auto file = dir / "pash.lock";
    {
        const FileLock lock = FileLock::Acquire(file, LockMode::Exclusive, 0ms);
    }
    FileLock lock = FileLock::Acquire(file, LockMode::Exclusive, 0ms);

    FileLock moved = std::move(lock);
    CHECK_FALSE(lock.Held()); // NOLINT(bugprone-use-after-move): the moved-from state is specified
    CHECK(moved.Held());
    CHECK(moved.Path() == file);

    FileLock other;
    CHECK_FALSE(other.Held());
    other = std::move(moved);
    CHECK(other.Held());
    other = FileLock();
    CHECK_FALSE(other.Held());
    CHECK_NOTHROW((void)FileLock::Acquire(file, LockMode::Exclusive, 0ms));
}

TEST_CASE("waiting gives up at the timeout, and succeeds once the holder lets go")
{
    const tests::TempDir dir;
    const auto file = dir / "pash.lock";
    FileLock holder = FileLock::Acquire(file, LockMode::Exclusive, 0ms);

    FileLock waited;
    std::thread waiter([&] { waited = FileLock::Acquire(file, LockMode::Exclusive, 5s); });
    std::this_thread::sleep_for(100ms);
    holder.Release();
    waiter.join();
    CHECK(waited.Held());
}

TEST_CASE("a lock needs its directory")
{
    const tests::TempDir dir;
    CHECK_THROWS_AS((void)FileLock::Acquire(dir / "missing" / "pash.lock", LockMode::Shared, 0ms), core::NotFound);
}

#ifdef PASH_PLATFORM_POSIX
TEST_CASE("a waiter that locked a deleted lock file locks the live one instead")
{
    const tests::TempDir dir;
    const auto file = dir / "pash.lock";
    FileLock holder = FileLock::Acquire(file, LockMode::Exclusive, 0ms);

    // The waiter opens the current file and waits on it. The holder then deletes the file (as `profile delete` does)
    // and lets go: the waiter gets the lock on a file nobody else can find, and must start over on the live one.
    FileLock waited;
    std::thread waiter([&] { waited = FileLock::Acquire(file, LockMode::Exclusive, 5s); });
    std::this_thread::sleep_for(100ms);
    std::filesystem::remove(file);
    holder.Release();
    waiter.join();

    REQUIRE(waited.Held());
    CHECK(std::filesystem::exists(file));
    CHECK_THROWS_AS((void)FileLock::Acquire(file, LockMode::Exclusive, 0ms), core::BusyError);
}

TEST_CASE("child processes do not inherit the lock")
{
    const tests::TempDir dir;
    const auto file = dir / "pash.lock";
    FileLock lock = FileLock::Acquire(file, LockMode::Exclusive, 0ms);

    // Like `git` started by the git plugin, possibly leaving background helpers behind.
    pid_t child = 0;
    char sh[] = "sh";
    char flag[] = "-c";
    char command[] = "sleep 5";
    char* argv[] = { sh, flag, command, nullptr };
    REQUIRE(::posix_spawnp(&child, "sh", nullptr, nullptr, argv, environ) == 0);

    lock.Release();
    CHECK_NOTHROW((void)FileLock::Acquire(file, LockMode::Exclusive, 0ms));

    ::kill(child, SIGKILL);
    int status = 0;
    ::waitpid(child, &status, 0);
}
#endif
