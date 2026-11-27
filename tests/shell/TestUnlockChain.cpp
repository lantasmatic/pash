#include "ShellTest.h"

#include "console/FakeTerminal.h"

#include <pash/console/Error.h>
#include <pash/core/Error.h>
#include <pash/core/Files.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

#ifdef PASH_PLATFORM_POSIX
#include <unistd.h>
#endif

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;

namespace
{

/// A console with no terminal, whose stderr is not a terminal (no spinner).
FakeConsole Headless()
{
    return FakeConsole({ 40, 10 }, false, false);
}

sdk::ExitCode CodeOf(const std::function<void()>& action)
{
    try
    {
        action();
    }
    catch (const sdk::Error& e)
    {
        return e.Code();
    }
    return sdk::ExitCode::Ok;
}

} // namespace

TEST_CASE("Open uses the first password that works, and returns the lock it holds")
{
    TestHome home;
    home.CreateProfile("alice", "password1", [](core::Vault& v) { v.CreateEntry(P("/work/github")); });
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& source = AddScripted(chain, { "password1" });

    OpenedVault opened =
        chain.Open(home.profiles.StoreFor("alice"), core::LockMode::Exclusive, "alice", PasswordPurpose::Unlock);
    CHECK(opened.lock.Held());
    CHECK(opened.lock.Mode() == core::LockMode::Exclusive);
    CHECK(opened.vault.GetVault().Find(P("/work/github")) != nullptr);
    REQUIRE(source.profiles.size() == 1);
    CHECK(source.profiles[0] == "alice");
    CHECK(source.requests[0].attempt == 1);
}

TEST_CASE("Open refuses a profile without a vault before asking for anything")
{
    TestHome home;
    home.profiles.CreateDirectory("empty");
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& source = AddScripted(chain, { "password1" });
    CHECK_THROWS_AS(
        chain.Open(home.profiles.StoreFor("empty"), core::LockMode::Shared, "empty", PasswordPurpose::Unlock),
        core::NotFound);
    CHECK(source.requests.empty());
}

TEST_CASE("No lock is held while a source asks for the password")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    const core::VaultStore store = home.profiles.StoreFor("alice");
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& source = AddScripted(chain, { "wrong-one", "password1" }, false, 3);
    int probes = 0;
    source.onTake = [&](const PasswordRequest&) {
        // Another process could take the exclusive lock right now.
        const core::FileLock probe = store.Lock(core::LockMode::Exclusive, std::chrono::milliseconds(0));
        CHECK(probe.Held());
        ++probes;
    };
    (void)chain.Open(store, core::LockMode::Exclusive, "alice", PasswordPurpose::Unlock);
    CHECK(probes == 2);
}

TEST_CASE("A source with retries is asked again after a wrong password, up to its limit")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    const core::VaultStore store = home.profiles.StoreFor("alice");

    {
        FakeConsole fake = Headless();
        UnlockChain chain(fake.console, kShortLockTimeout);
        ScriptedSource& source = AddScripted(chain, { "bad1", "bad2", "password1" }, false, 3);
        CHECK_NOTHROW((void)chain.Open(store, core::LockMode::Shared, "alice", PasswordPurpose::Unlock));
        CHECK(source.requests.size() == 3);
        CHECK(source.requests[2].attempt == 3);
        CHECK(fake.err.str().find("wrong password, try again") != std::string::npos);
    }
    {
        FakeConsole fake = Headless();
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "bad1", "bad2", "bad3", "password1" }, false, 3);
        CHECK_THROWS_AS((void)chain.Open(store, core::LockMode::Shared, "alice", PasswordPurpose::Unlock),
                        core::AuthError);
    }
}

TEST_CASE("A wrong password from a single-shot source falls through to the next one")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& command = AddScripted(chain, { "stale" });
    ScriptedSource& terminal = AddScripted(chain, { "password1" }, false, 3);
    CHECK_NOTHROW(
        (void)chain.Open(home.profiles.StoreFor("alice"), core::LockMode::Shared, "alice", PasswordPurpose::Unlock));
    CHECK(command.requests.size() == 1);
    CHECK(terminal.requests.size() == 1);
    CHECK(fake.err.str().find("does not open 'alice'") != std::string::npos);
}

TEST_CASE("A single-shot source with a wrong password and nothing after it is an authentication failure")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    AddScripted(chain, { "stale" });
    AddScripted(chain, {}, false, 3); // like a terminal source without a terminal
    CHECK_THROWS_AS(
        (void)chain.Open(home.profiles.StoreFor("alice"), core::LockMode::Shared, "alice", PasswordPurpose::Unlock),
        core::AuthError);
}

TEST_CASE("An explicit source is the only one, and fails at once")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    const core::VaultStore store = home.profiles.StoreFor("alice");

    {
        FakeConsole fake = Headless();
        UnlockChain chain(fake.console, kShortLockTimeout);
        ScriptedSource& other = AddScripted(chain, { "password1" }, false, 3);
        AddScripted(chain, { "wrong-one" }, true);
        CHECK_THROWS_AS((void)chain.Open(store, core::LockMode::Shared, "alice", PasswordPurpose::Unlock),
                        core::AuthError);
        CHECK(other.requests.empty());
    }
    {
        FakeConsole fake = Headless();
        UnlockChain chain(fake.console, kShortLockTimeout);
        ScriptedSource& other = AddScripted(chain, { "password1" }, false, 3);
        AddScripted(chain, {}, true); // the input ended
        CHECK(CodeOf([&] { (void)chain.Open(store, core::LockMode::Shared, "alice", PasswordPurpose::Unlock); }) ==
              sdk::ExitCode::NeedsInteraction);
        CHECK(other.requests.empty());
    }
}

TEST_CASE("Without any password the chain needs interaction")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    chain.Add(std::make_unique<TerminalPasswordSource>(fake.console)); // no terminal
    CHECK(CodeOf([&] {
              (void)chain.Open(home.profiles.StoreFor("alice"), core::LockMode::Shared, "alice",
                               PasswordPurpose::Unlock);
          }) == sdk::ExitCode::NeedsInteraction);
}

TEST_CASE("Open waits for the lock only after it has the password")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    const core::VaultStore store = home.profiles.StoreFor("alice");
    const core::FileLock held = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);

    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& source = AddScripted(chain, { "password1" });
    CHECK_THROWS_AS((void)chain.Open(store, core::LockMode::Shared, "alice", PasswordPurpose::Unlock), core::BusyError);
    CHECK(source.requests.size() == 1);
}

TEST_CASE("NewPassword takes one line from an explicit source and checks its length")
{
    FakeConsole fake = Headless();
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "long enough" }, true);
        CHECK(chain.NewPassword("alice").View() == "long enough");
    }
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "short" }, true);
        CHECK(CodeOf([&] { (void)chain.NewPassword("alice"); }) == sdk::ExitCode::Error);
    }
    {
        // The length counts code points: four of them in eight bytes are too short, eight are enough.
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9" }, true);
        CHECK(CodeOf([&] { (void)chain.NewPassword("alice"); }) == sdk::ExitCode::Error);
    }
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9" }, true);
        CHECK(chain.NewPassword("alice").Size() == 16);
    }
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "bad\xFFutf8!!" }, true);
        CHECK(CodeOf([&] { (void)chain.NewPassword("alice"); }) == sdk::ExitCode::Error);
    }
}

TEST_CASE("NewPassword asks again on a terminal, and never asks password-command")
{
    FakeConsole fake = Headless();
    UnlockChain chain(fake.console, kShortLockTimeout);
    ScriptedSource& command = AddScripted(chain, { "from-command" });
    command.supportsNew = false;
    ScriptedSource& terminal = AddScripted(chain, { "short", "long enough" }, false, 3);
    CHECK(chain.NewPassword("alice").View() == "long enough");
    CHECK(command.requests.empty());
    CHECK(terminal.requests.size() == 2);

    UnlockChain none(fake.console, kShortLockTimeout);
    CHECK(CodeOf([&] { (void)none.NewPassword("alice"); }) == sdk::ExitCode::NeedsInteraction);
}

TEST_CASE("CommandPasswordSource runs the command with PASH_PROFILE and strips the line break")
{
    FakeConsole fake = Headless();
    platform::SpawnSpec seen;
    CommandPasswordSource source("secret-tool lookup 'pash vault' x", fake.console,
                                 [&](const platform::SpawnSpec& spec) {
                                     seen = spec;
                                     spec.output->Append("password1\r\n");
                                     return platform::SpawnResult{ 0, false };
                                 });
    CHECK_FALSE(source.Explicit());
    CHECK_FALSE(source.Supports(PasswordPurpose::NewPassword));
    CHECK(source.Supports(PasswordPurpose::Reauth));

    const auto password = source.Take({ "alice", PasswordPurpose::Unlock, 1 });
    REQUIRE(password);
    CHECK(password->View() == "password1");
    CHECK(seen.argv == std::vector<std::string>{ "secret-tool", "lookup", "pash vault", "x" });
    REQUIRE(seen.environment.size() == 1);
    CHECK(seen.environment[0] == std::pair<std::string, std::string>{ "PASH_PROFILE", "alice" });
    CHECK(fake.err.str().empty());
}

TEST_CASE("CommandPasswordSource turns failures into warnings")
{
    FakeConsole fake = Headless();
    const auto take = [&](Spawner spawn) {
        CommandPasswordSource source("cmd", fake.console, std::move(spawn));
        return source.Take({ "alice", PasswordPurpose::Unlock, 1 });
    };
    CHECK_FALSE(take([](const platform::SpawnSpec&) { return platform::SpawnResult{ 1, false }; }));
    CHECK(fake.err.str().find("exited with status 1") != std::string::npos);
    CHECK_FALSE(take([](const platform::SpawnSpec& spec) {
        spec.output->Append("\n");
        return platform::SpawnResult{ 0, false };
    }));
    CHECK(fake.err.str().find("printed no password") != std::string::npos);
    CHECK_FALSE(take([](const platform::SpawnSpec&) -> platform::SpawnResult { throw core::IoError("cannot run"); }));
    CHECK(fake.err.str().find("failed: cannot run") != std::string::npos);

    CommandPasswordSource broken("cmd 'unterminated", fake.console,
                                 [](const platform::SpawnSpec&) { return platform::SpawnResult{ 0, false }; });
    CHECK_FALSE(broken.Take({ "alice", PasswordPurpose::Unlock, 1 }));
}

TEST_CASE("TerminalPasswordSource asks on the terminal, twice for a new password")
{
    {
        FakeConsole fake = Headless();
        TerminalPasswordSource source(fake.console);
        CHECK(source.Attempts() == 3);
        CHECK_FALSE(source.Take({ "alice", PasswordPurpose::Unlock, 1 }));
    }
    {
        FakeConsole fake({ 60, 10 }, false, true);
        fake.Fake().Type("password1").Type("\r");
        TerminalPasswordSource source(fake.console);
        const auto password = source.Take({ "alice", PasswordPurpose::Unlock, 1 });
        REQUIRE(password);
        CHECK(password->View() == "password1");
        CHECK(fake.Fake().screen.Row(0).find("Master password for 'alice':") == 0);
    }
    {
        FakeConsole fake({ 60, 10 }, false, true);
        fake.Fake().Type("new password").Type("\r").Type("new password").Type("\r");
        TerminalPasswordSource source(fake.console);
        const auto password = source.Take({ "alice", PasswordPurpose::NewPassword, 1 });
        REQUIRE(password);
        CHECK(password->View() == "new password");
    }
    {
        FakeConsole fake({ 60, 10 }, false, true);
        fake.Fake().Type("pass").Type("\x03");
        TerminalPasswordSource source(fake.console);
        CHECK_THROWS_AS(source.Take({ "alice", PasswordPurpose::Unlock, 1 }), console::InterruptedError);
    }
}

#ifdef PASH_PLATFORM_POSIX
TEST_CASE("FdPasswordSource reads one line per password")
{
    int fds[2];
    REQUIRE(pipe(fds) == 0);
    const std::string text = "old password\nnew password\n";
    REQUIRE(write(fds[1], text.data(), text.size()) == static_cast<ssize_t>(text.size()));
    close(fds[1]);

    FdPasswordSource source(fds[0]);
    CHECK(source.Explicit());
    CHECK(source.Describe() == "file descriptor " + std::to_string(fds[0]));
    CHECK(source.Take({ "alice", PasswordPurpose::Reauth, 1 })->View() == "old password");
    CHECK(source.Take({ "alice", PasswordPurpose::NewPassword, 1 })->View() == "new password");
    CHECK_FALSE(source.Take({ "alice", PasswordPurpose::Unlock, 1 }));
    close(fds[0]);

    CHECK(FdPasswordSource(0).Describe() == "standard input");
}
#endif

TEST_CASE("OpenCopy opens a copy with the password it was saved with, and tells whether that is the current one")
{
    TestHome home;
    home.CreateProfile("alice", "password1", [](core::Vault& v) { v.CreateEntry(P("/work/github")); });
    const core::VaultStore store = home.profiles.StoreFor("alice");
    const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
    core::UnlockedVault current = store.Open(lock, algo::SecureString("password1"));
    const std::vector<std::byte> copy = core::ReadFile(store.DatabaseFile(), core::kMaxVaultFileSize);
    // The same password set anew: another salt, so the key does not open the copy, but the password does.
    (void)store.ChangePassword(lock, current, algo::SecureString("password1"));
    REQUIRE_FALSE(current.OpenCopy(copy));

    FakeConsole fake = Headless();
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        ScriptedSource& source = AddScripted(chain, { "wrong password", "password1" }, false, 2);
        const OpenedCopy opened = chain.OpenCopy(copy, "alice", "origin/main", current);
        CHECK(opened.copy.GetVault().Find(P("/work/github")) != nullptr);
        CHECK(opened.currentPassword);
        REQUIRE(source.requests.size() == 2);
        CHECK(source.requests[0].purpose == PasswordPurpose::Copy);
        CHECK(source.requests[0].origin == "origin/main");
        CHECK(source.requests[1].attempt == 2);
        CHECK(fake.err.str().find("wrong password, try again") != std::string::npos);
        // Its key opens further copies with that salt.
        CHECK(opened.copy.OpenCopy(copy));
    }

    // Changed here since: the copy's password is not the current one any more.
    (void)store.ChangePassword(lock, current, algo::SecureString("password2"));
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "password1" });
        CHECK_FALSE(chain.OpenCopy(copy, "alice", "origin/main", current).currentPassword);
    }
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        AddScripted(chain, { "password2" }, true);
        CHECK_THROWS_AS((void)chain.OpenCopy(copy, "alice", "origin/main", current), core::AuthError);
    }
    {
        UnlockChain chain(fake.console, kShortLockTimeout);
        try
        {
            (void)chain.OpenCopy(copy, "alice", "origin/main", current);
            FAIL("no error");
        }
        catch (const sdk::Error& e)
        {
            CHECK(e.Code() == sdk::ExitCode::NeedsInteraction);
            CHECK(std::string(e.what()) ==
                  "cannot ask for the master password of 'alice' on origin/main: there is no terminal");
        }
    }
}

TEST_CASE("TerminalPasswordSource names where a copy comes from")
{
    FakeConsole fake({ 70, 10 }, false, true);
    fake.Fake().Type("password1").Type("\r");
    TerminalPasswordSource source(fake.console);
    const auto password = source.Take({ "alice", PasswordPurpose::Copy, 1, "origin/main" });
    REQUIRE(password);
    CHECK(password->View() == "password1");
    CHECK(fake.Fake().screen.Row(0).find("Master password of 'alice' on origin/main:") == 0);
}
