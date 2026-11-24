#include "ShellTest.h"

#include "Shell.h"

#include "console/FakeTerminal.h"

#include <pash/console/History.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;

namespace
{

/**
 * @brief A real Shell over a fake console and a temporary home, with a scripted, explicit password source (as if
 * from --password-stdin): it is the only source, and a wrong password fails at once.
 */
struct ShellFixture
{
    explicit ShellFixture(std::vector<std::string> passwords = {}, std::vector<std::string> options = {},
                          bool terminal = false, ShellHooks hooks = {})
        : fake({ 100, 20 }, false, terminal), shell(fake.console, std::move(hooks))
    {
        std::vector<std::string> args = { "pash", "--home", home.dir.Path().string(), "--no-plugins" };
        args.insert(args.end(), options.begin(), options.end());
        std::vector<char*> argv;
        for (std::string& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        const auto stop = shell.Initialize(static_cast<int>(args.size()), argv.data());
        REQUIRE_FALSE(stop);

        auto scripted = std::make_unique<ScriptedSource>(std::move(passwords), true);
        source = scripted.get();
        shell.Unlock().Add(std::move(scripted));
    }

    sdk::ExitCode Run(std::vector<std::string> args, DispatchMode mode = DispatchMode::OneShot())
    {
        return shell.GetDispatcher().Dispatch(args, mode);
    }

    sdk::ExitCode Repl(std::vector<std::string> args)
    {
        shell.GetSession().SetInteractive(true);
        return Run(std::move(args), DispatchMode::Repl());
    }

    std::string Out() const
    {
        return fake.out.str();
    }

    std::string Err() const
    {
        return fake.err.str();
    }

    void ClearOutput()
    {
        fake.out.str({});
        fake.err.str({});
    }

    bool Opens(std::string_view profile, std::string_view password) const
    {
        const core::VaultStore store = home.profiles.StoreFor(profile);
        const core::FileLock lock = store.Lock(core::LockMode::Shared, kShortLockTimeout);
        try
        {
            (void)store.Open(lock, algo::SecureString(password));
            return true;
        }
        catch (const core::AuthError&)
        {
            return false;
        }
    }

    TestHome home;
    FakeConsole fake;
    Shell shell;
    ScriptedSource* source = nullptr;
};

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

void MakeLegacy(const TestHome& home, std::string_view name)
{
    home.profiles.CreateDirectory(name);
    std::ofstream(home.profiles.Root() / std::string(name) / "config") << "x";
    std::ofstream(home.profiles.Root() / std::string(name) / "data") << "x";
}

} // namespace

TEST_CASE("profile create makes a profile that opens with the new password")
{
    ShellFixture f({ "correct horse" });
    CHECK(f.Run({ "profile", "create", "alice" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Err(), "created profile 'alice'"));
    REQUIRE(f.home.profiles.Find("alice"));
    CHECK(f.home.profiles.Find("alice")->state == ProfileState::Ready);
    CHECK(f.Opens("alice", "correct horse"));
    CHECK(f.source->requests.at(0).purpose == PasswordPurpose::NewPassword);
}

TEST_CASE("profile create checks the name and the password before creating anything")
{
    ShellFixture f({ "short", "long enough" });
    f.home.CreateProfile("alice", "password1");

    CHECK(f.Run({ "profile", "create", "Alice" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "a profile named 'alice' already exists"));
    CHECK(f.Run({ "profile", "create", "bad.name" }) == sdk::ExitCode::Error);
    CHECK(f.source->requests.empty());

    CHECK(f.Run({ "profile", "create", "bob" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "at least 8 characters"));
    CHECK_FALSE(f.home.profiles.Find("bob"));

    ShellFixture none; // no password at all
    CHECK(none.Run({ "profile", "create", "bob" }) == sdk::ExitCode::NeedsInteraction);
    CHECK_FALSE(none.home.profiles.Find("bob"));
}

TEST_CASE("profile list marks the profile in use and notes the others")
{
    {
        ShellFixture f;
        CHECK(f.Run({ "profile", "list" }) == sdk::ExitCode::Ok);
        CHECK(f.Out().empty());
        CHECK(Contains(f.Err(), "no profiles yet"));
    }
    {
        ShellFixture f;
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run({ "profile", "list" }) == sdk::ExitCode::Ok);
        CHECK(f.Out() == "* alice\n");
    }
    {
        ShellFixture f;
        f.home.CreateProfile("alice", "password1");
        f.home.CreateProfile("bob", "password1");
        f.home.profiles.CreateDirectory("empty");
        MakeLegacy(f.home, "old");
        CHECK(f.Run({ "profile", "list" }) == sdk::ExitCode::Ok);
        // Several profiles and no choice: none is marked.
        CHECK(f.Out() == "  alice\n  bob\n  empty  (no vault)\n  old    (PassBashPro profile, see 'pash help "
                         "import-legacy')\n");
    }
    {
        ShellFixture f({}, { "-u", "bob" });
        f.home.CreateProfile("alice", "password1");
        f.home.CreateProfile("bob", "password1");
        CHECK(f.Run({ "profile", "list" }) == sdk::ExitCode::Ok);
        CHECK(f.Out() == "  alice\n* bob\n");
    }
}

TEST_CASE("profile info describes a profile without unlocking it")
{
    ShellFixture f;
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Run({ "profile", "info" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "profile    alice\n"));
    CHECK(Contains(f.Out(), "key        Argon2id, 8 KiB, 1 pass, 1 lane\n"));
    CHECK(Contains(f.Out(), "backup     no\n"));
    CHECK(Contains(f.Out(), " UTC\n"));
    CHECK(f.source->requests.empty());

    MakeLegacy(f.home, "old");
    f.ClearOutput();
    CHECK(f.Run({ "profile", "info", "old" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "PassBashPro"));

    CHECK(f.Run({ "profile", "info", "Alice" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "did you mean 'alice'?"));
}

TEST_CASE("profile delete needs a confirmation and the profile's password")
{
    SUBCASE("without --yes and without a terminal")
    {
        ShellFixture f({ "password1" });
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run({ "profile", "delete", "alice" }) == sdk::ExitCode::NeedsInteraction);
        CHECK(f.home.profiles.Find("alice"));
        CHECK(f.source->requests.empty());
    }
    SUBCASE("with a wrong password")
    {
        ShellFixture f({ "wrong-one" }, { "--yes" });
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run({ "profile", "delete", "alice" }) == sdk::ExitCode::AuthFailed);
        CHECK(f.Opens("alice", "password1"));
    }
    SUBCASE("with the right one")
    {
        ShellFixture f({ "password1" }, { "--yes" });
        f.home.CreateProfile("alice", "password1");
        std::filesystem::create_directories(f.home.profiles.Root() / "alice" / "archive");
        CHECK(f.Run({ "profile", "delete", "alice" }) == sdk::ExitCode::Ok);
        CHECK_FALSE(f.home.profiles.Find("alice"));
        CHECK_FALSE(std::filesystem::exists(f.home.profiles.Root() / "alice"));
        REQUIRE(f.source->requests.size() == 1);
        CHECK(f.source->requests[0].purpose == PasswordPurpose::Reauth);
    }
    SUBCASE("a profile without a vault needs no password")
    {
        ShellFixture f({}, { "--yes" });
        MakeLegacy(f.home, "old");
        CHECK(f.Run({ "profile", "delete", "old" }) == sdk::ExitCode::Ok);
        CHECK_FALSE(f.home.profiles.Find("old"));
    }
    SUBCASE("the interactive shell forgets the profile it was on")
    {
        ShellFixture f({ "password1", "password1" }, { "--yes" });
        f.home.CreateProfile("alice", "password1");
        f.shell.GetSession().SetInteractive(true);
        f.shell.GetSession().UseProfile("alice");
        CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
        CHECK(f.Repl({ "profile", "delete", "alice" }) == sdk::ExitCode::Ok);
        CHECK_FALSE(f.shell.GetSession().CurrentProfile());
        CHECK_FALSE(f.shell.GetSession().IsUnlocked());
    }
}

TEST_CASE("profile rename moves a profile, and the session follows")
{
    ShellFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1");
    f.home.CreateProfile("bob", "password1");

    CHECK(f.Run({ "profile", "rename", "alice", "BOB" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "a profile named 'bob' already exists"));

    f.shell.GetSession().SetInteractive(true);
    f.shell.GetSession().UseProfile("alice");
    CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
    CHECK(f.Repl({ "profile", "rename", "alice", "carol" }) == sdk::ExitCode::Ok);
    CHECK(f.home.profiles.Find("carol"));
    CHECK_FALSE(f.home.profiles.Find("alice"));
    CHECK(f.shell.GetSession().CurrentProfile() == "carol");
    CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok); // still unlocked, no new password
    CHECK(f.source->requests.size() == 1);
}

TEST_CASE("profile passwd asks for the current password, then the new one")
{
    SUBCASE("it works, and --rehash raises the key cost")
    {
        ShellFixture f({ "password1", "new password" });
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run({ "profile", "passwd", "--rehash" }) == sdk::ExitCode::Ok);
        CHECK(f.Opens("alice", "new password"));
        CHECK_FALSE(f.Opens("alice", "password1"));
        CHECK(f.home.profiles.StoreFor("alice").Inspect().header.kdf == algo::KdfParams{});
        REQUIRE(f.source->requests.size() == 2);
        CHECK(f.source->requests[0].purpose == PasswordPurpose::Reauth);
        CHECK(f.source->requests[1].purpose == PasswordPurpose::NewPassword);
    }
    SUBCASE("without --rehash the key cost stays")
    {
        ShellFixture f({ "password1", "new password" });
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run({ "profile", "passwd" }) == sdk::ExitCode::Ok);
        CHECK(f.home.profiles.StoreFor("alice").Inspect().header.kdf == kTinyKdf);
    }
    SUBCASE("a wrong current password or a short new one changes nothing")
    {
        ShellFixture wrong({ "wrong-one", "new password" });
        wrong.home.CreateProfile("alice", "password1");
        CHECK(wrong.Run({ "profile", "passwd" }) == sdk::ExitCode::AuthFailed);
        CHECK(wrong.Opens("alice", "password1"));

        ShellFixture shortPassword({ "password1", "short" });
        shortPassword.home.CreateProfile("alice", "password1");
        CHECK(shortPassword.Run({ "profile", "passwd" }) == sdk::ExitCode::Error);
        CHECK(shortPassword.Opens("alice", "password1"));
    }
    SUBCASE("the interactive shell keeps the vault unlocked under the new password")
    {
        ShellFixture f({ "password1", "password1", "new password" });
        f.home.CreateProfile("alice", "password1");
        f.shell.GetSession().SetInteractive(true);
        f.shell.GetSession().UseProfile("alice");
        CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
        CHECK(f.Repl({ "profile", "passwd" }) == sdk::ExitCode::Ok);
        CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
        CHECK(f.source->requests.size() == 3);
    }
}

TEST_CASE("profile use switches the interactive shell only")
{
    ShellFixture f;
    f.home.CreateProfile("alice", "password1");
    f.home.CreateProfile("bob", "password1");
    CHECK(f.Run({ "profile", "use", "bob" }) == sdk::ExitCode::Usage);
    CHECK(f.Repl({ "profile", "use", "bob" }) == sdk::ExitCode::Ok);
    CHECK(f.shell.GetSession().CurrentProfile() == "bob");
    CHECK(f.Repl({ "profile", "use", "nobody" }) == sdk::ExitCode::Error);
    CHECK(f.shell.GetSession().CurrentProfile() == "bob");
}

TEST_CASE("lock and unlock")
{
    ShellFixture f({ "password1", "password1" });
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Run({ "lock" }) == sdk::ExitCode::Usage);
    CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
    CHECK(f.shell.GetSession().IsUnlocked());
    CHECK(Contains(f.Err(), "unlocked 'alice'"));
    CHECK(f.Repl({ "lock" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(f.shell.GetSession().IsUnlocked());
    CHECK(Contains(f.Err(), "locked; the next vault command asks for the master password"));
    CHECK(f.Repl({ "unlock" }) == sdk::ExitCode::Ok);
    CHECK(f.source->requests.size() == 2);
}

TEST_CASE("exit asks the interactive shell to stop, with a status")
{
    ShellFixture f;
    CHECK(f.Run({ "exit" }) == sdk::ExitCode::Usage);
    CHECK_FALSE(f.shell.TakeExitRequest());
    CHECK(f.Repl({ "exit" }) == sdk::ExitCode::Ok);
    CHECK(f.shell.TakeExitRequest() == 0);
    CHECK_FALSE(f.shell.TakeExitRequest());
    CHECK(f.Repl({ "quit", "3" }) == sdk::ExitCode::Ok);
    CHECK(f.shell.TakeExitRequest() == 3);
    CHECK(f.Repl({ "q", "256" }) == sdk::ExitCode::Usage);
}

TEST_CASE("history lists and forgets the lines of the interactive shell")
{
    ShellFixture f;
    CHECK(f.Repl({ "history" }) == sdk::ExitCode::Error);

    console::History history;
    history.Add("ls /work");
    history.Add("cat \x1b[31mred");
    f.shell.SetHistory(&history);
    CHECK(f.Repl({ "history" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "    1  ls /work\n    2  cat ^[[31mred\n");
    CHECK(f.Repl({ "history", "-c" }) == sdk::ExitCode::Ok);
    CHECK(history.Empty());
    f.shell.SetHistory(nullptr);
}

TEST_CASE("clear erases the screen and the scrollback")
{
    ShellFixture f({}, {}, true);
    CHECK(f.Repl({ "cls" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.fake.Fake().output, "\x1b[2J"));
    CHECK(Contains(f.fake.Fake().output, "\x1b[3J"));
}

TEST_CASE("help knows where it runs")
{
    ShellFixture f;
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "Usage: pash [OPTIONS] COMMAND [ARGS...]"));
    CHECK(Contains(f.Out(), "exit, quit, q"));
    CHECK(Contains(f.Out(), "[interactive shell only]"));
    CHECK(Contains(f.Out(), "unlock"));

    f.ClearOutput();
    CHECK(f.Repl({ "help" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Out(), "interactive shell only"));

    f.ClearOutput();
    const DispatchMode nested = DispatchMode::Nested(sdk::CommandFlag::EntryScoped);
    CHECK(f.Run({ "help" }, nested) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "Commands of this nested shell"));
    CHECK(Contains(f.Out(), "exit, quit, q"));
    CHECK_FALSE(Contains(f.Out(), "profile"));
    CHECK_FALSE(Contains(f.Out(), "version"));
    CHECK(f.Run({ "help", "profile" }, nested) == sdk::ExitCode::Usage);

    f.ClearOutput();
    CHECK(f.Run({ "help", "profile" }) == sdk::ExitCode::Ok);
    for (const char* subcommand : { "list", "create", "info", "delete", "rename", "passwd", "use" })
    {
        CHECK(Contains(f.Out(), subcommand));
    }
}

TEST_CASE("clip copies a field: the first sensitive one, or the one named")
{
    ClipboardFixture clipboard;
    ShellFixture f({ "password1", "password1", "password1", "password1" }, {}, false, clipboard.Hooks());
    f.home.CreateProfile("alice", "password1", [](core::Vault& v) {
        v.CreateEntry(P("/work/github"));
        v.SetField(P("/work/github"), "user", "tony");
        v.SetField(P("/work/github"), "password", "hunter2");
        v.CreateEntry(P("/work/plain"));
        v.SetField(P("/work/plain"), "url", "https://example.com");
    });

    CHECK(f.Run({ "clip", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "hunter2");
    CHECK(Contains(f.Err(), "copied 'password' of /work/github; the clipboard is cleared in 30 s"));
    REQUIRE(clipboard.requests->size() == 1);
    CHECK(clipboard.requests->at(0).delay == std::chrono::seconds(30));

    CHECK(f.Run({ "copy", "/work/github", "user" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "tony");

    f.ClearOutput();
    CHECK(f.Run({ "clip", "/work/plain" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "'/work/plain' has no sensitive field"));
    CHECK(Contains(f.Err(), "hint: name the field to copy: clip /work/plain FIELD"));
    CHECK(clipboard.state->text == "tony");

    // Outside a nested shell the entry must be named.
    CHECK(f.Run({ "clip" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "missing ENTRY"));
    CHECK(f.source->requests.size() == 4);
}

TEST_CASE("clip --text and --clear need no profile and no password")
{
    ClipboardFixture clipboard;
    ShellFixture f({}, {}, false, clipboard.Hooks());
    CHECK(f.Run({ "clip", "--text", "some text" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "some text");
    CHECK(Contains(f.Err(), "copied the text"));
    CHECK(f.Run({ "clip", "--clear" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(clipboard.state->text);
    CHECK(f.source->requests.empty());

    CHECK(f.Run({ "clip", "--text", "x", "/work/github" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "clip", "--text", "x", "--clear" }) == sdk::ExitCode::Usage);
}

TEST_CASE("clip without a clipboard fails cleanly")
{
    ShellFixture f; // tests have no clipboard unless they bring one
    CHECK(f.Run({ "clip", "--text", "x" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "pash: clip: no clipboard is available"));
}
