#include "ShellTest.h"

#include "Repl.h"
#include "Shell.h"

#include "console/FakeTerminal.h"

#include <pash/core/Error.h>
#include <pash/sdk/Error.h>
#include <pash/sdk/Version.h>

#include <doctest/doctest.h>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;
using pash::console::test::FakeTerminal;

namespace
{

void FillWork(core::Vault& vault)
{
    vault.CreateEntry(P("/work/github"));
    vault.SetField(P("/work/github"), "user", "tony");
}

/**
 * @brief A real Shell on a fake terminal, with the test-vault plugin, over a temporary home. Its passwords are typed
 * on the terminal, as a user would.
 */
struct ReplFixture
{
    explicit ReplFixture(std::vector<std::string> options = {}, std::string config = {}, ShellHooks hooks = {})
        // Tall enough that nothing scrolls off the screen during a test.
        : fake({ 100, 200 }, false, true), shell(fake.console, std::move(hooks))
    {
        if (!config.empty())
        {
            tests::WriteFile(home.dir / "pash.conf", config);
        }
        args = { "pash", "--home", home.dir.Path().string(), "--plugin-dir", PASH_TEST_PLUGIN_DIR };
        args.insert(args.end(), options.begin(), options.end());
    }

    /**
     * @brief Parse the command line and load the plugins. Done late, so tests can create profiles first.
     */
    void Start()
    {
        std::vector<char*> argv;
        for (std::string& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        REQUIRE_FALSE(shell.Initialize(static_cast<int>(args.size()), argv.data()));
    }

    /**
     * @brief Start, then run what the command line says: the REPL when there is no command.
     */
    int Run()
    {
        Start();
        return shell.Execute();
    }

    FakeTerminal& Keys()
    {
        return fake.Fake();
    }

    /// What the terminal shows now: prompts and lines as typed, without the redraws in between.
    std::string Terminal()
    {
        return fake.Fake().screen.Text();
    }

    core::Vault OnDisk(std::string_view profile, std::string_view password) const
    {
        const core::VaultStore store = home.profiles.StoreFor(profile);
        const core::FileLock lock = store.Lock(core::LockMode::Shared, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString(password));
        return vault.GetVault();
    }

    TestHome home;
    FakeConsole fake;
    Shell shell;
    std::vector<std::string> args;
};

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

std::size_t Count(const std::string& text, std::string_view part)
{
    std::size_t count = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size()))
    {
        ++count;
    }
    return count;
}

} // namespace

TEST_CASE("the REPL starts locked and unlocks at the first command that needs it")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-profile\r"); // Profile access: no password yet
    f.Keys().Type("test-read\r");    // Read access: asked now
    f.Keys().Type("password1").Type("\r");
    f.Keys().Type("test-write $0 note 'hello world'\r"); // unlocked from now on
    f.Keys().Type("test-read\r");
    f.Keys().Type("\x04");

    CHECK(f.Run() == 0);
    const std::string screen = f.Terminal();
    CHECK(Count(screen, "Master password for 'alice':") == 1);
    // The prompt came only once a command needed the vault.
    CHECK(screen.find("alice:/$ test-profile") < screen.find("Master password for 'alice':"));
    CHECK(screen.find("alice:/$ test-read") < screen.find("Master password for 'alice':"));
    CHECK(Contains(f.fake.out.str(), "profile alice has a vault\n"));
    CHECK(Contains(f.fake.out.str(), "$0 /work/github user=tony\n"));
    CHECK(Contains(f.fake.out.str(), "$0 /work/github user=tony note=hello world\n"));
    CHECK(f.OnDisk("alice", "password1").GetField(P("/work/github"), "note").value == "hello world");
    CHECK_FALSE(f.shell.GetSession().IsUnlocked()); // wiped when the REPL ends
}

TEST_CASE("a REPL that only runs commands without the vault never asks for the password")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1");
    f.Keys().Type("test-profile\r").Type("help\r").Type("profile list\r");
    CHECK(f.Run() == 0);
    CHECK_FALSE(Contains(f.Terminal(), "Master password"));
}

TEST_CASE("unlock-at-start = true asks for the password when the REPL starts")
{
    {
        ReplFixture f({}, "unlock-at-start = true\n");
        f.home.CreateProfile("alice", "password1", FillWork);
        f.Keys().Type("password1").Type("\r").Type("test-read\r");
        CHECK(f.Run() == 0);
        const std::string screen = f.Terminal();
        CHECK(Count(screen, "Master password for 'alice':") == 1);
        CHECK(screen.find("Master password for 'alice':") < screen.find("alice:/$ test-read"));
        CHECK(Contains(f.fake.out.str(), "$0 /work/github user=tony\n"));
    }
    {
        // Then a wrong password, or Ctrl-C, ends the shell before it starts.
        ReplFixture f({}, "unlock-at-start = true\n");
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("wrong1\r").Type("wrong2\r").Type("wrong3\r").Type("test-profile\r");
        CHECK(f.Run() == 3);
        CHECK(Count(f.Terminal(), "Master password for 'alice':") == 3);
        CHECK_FALSE(Contains(f.fake.out.str(), "profile alice"));
    }
    {
        ReplFixture f({}, "unlock-at-start = true\n");
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("pass").Type("\x03");
        CHECK(f.Run() == 130);
    }
}

TEST_CASE("the REPL ends with the status of its last command, or the one given to exit")
{
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("test-read /missing\r").Type("password1\r");
        CHECK(f.Run() == 1); // the input ended: Ctrl-D
    }
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("exit 5\r").Type("test-write /never x y\r");
        CHECK(f.Run() == 5);
        CHECK(f.OnDisk("alice", "password1").Find(P("/never")) == nullptr);
    }
}

TEST_CASE("the interactive shell starts with the banner, on the terminal, unless told to be quiet")
{
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run() == 0);
        const std::string screen = f.Terminal();
        CHECK(Contains(screen, "|  _ \\ / \\  / ___|| | | |"));
        CHECK(Contains(screen, "pash " PASH_VERSION));
        CHECK(Contains(screen, "Type 'help' for commands, Tab to complete, Ctrl-D to exit."));
        CHECK(screen.find("pash " PASH_VERSION) < screen.find("alice:/$"));
        CHECK(Count(screen, "pash " PASH_VERSION) == 1);
        CHECK_FALSE(Contains(f.fake.out.str(), PASH_VERSION)); // never into stdout
    }
    {
        ReplFixture f({ "-q" });
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run() == 0);
        CHECK_FALSE(Contains(f.Terminal(), "Type 'help'"));
        CHECK(Contains(f.Terminal(), "alice:/$"));
    }
    {
        ReplFixture f({}, "banner = false\n");
        f.home.CreateProfile("alice", "password1");
        CHECK(f.Run() == 0);
        CHECK_FALSE(Contains(f.Terminal(), "Type 'help'"));
    }
}

TEST_CASE("with no profile, the REPL offers to create one")
{
    {
        ReplFixture f;
        f.Keys().Type("y").Type("carol\r").Type("password1\r").Type("password1\r");
        f.Keys().Type("test-read\r").Type("password1\r");
        CHECK(f.Run() == 0);
        const std::string screen = f.Terminal();
        CHECK(Contains(screen, "There is no profile yet. Create one now?"));
        CHECK(Contains(screen, "Name of the new profile: carol"));
        CHECK(Count(screen, "New master password for 'carol':") == 1);
        CHECK(Contains(f.fake.err.str(), "created profile 'carol'"));
        CHECK(Contains(screen, "carol:/$ test-read"));
        CHECK(f.OnDisk("carol", "password1").Find(P("/")) != nullptr);
    }
    {
        // A name pash cannot take is asked again, as typed, so it can be corrected.
        ReplFixture f;
        f.Keys().Type("y").Type("no way\r").Type("\x15").Type("dave\r").Type("password1\r").Type("password1\r");
        CHECK(f.Run() == 0);
        CHECK(Count(f.Terminal(), "Name of the new profile:") == 2);
        CHECK(f.home.profiles.Find("dave"));
    }
    {
        // The name asked for with -u is offered.
        ReplFixture f({ "-u", "bob" });
        f.Keys().Type("y").Type("\r").Type("password1\r").Type("password1\r");
        CHECK(f.Run() == 0);
        CHECK(f.home.profiles.Find("bob"));
        CHECK(Contains(f.Terminal(), "bob:/$"));
    }
    {
        // Saying no ends the shell as before.
        ReplFixture f;
        f.Keys().Type("n");
        CHECK(f.Run() == 1);
        CHECK(Contains(f.fake.err.str(), "no profile found"));
    }
    {
        ReplFixture f;
        f.Keys().Type("y").Type("carol\r").Type("pass").Type("\x03");
        CHECK(f.Run() == 130);
        CHECK_FALSE(f.home.profiles.Find("carol")); // nothing left behind
    }
    {
        ReplFixture f;
        f.Keys().Type("\x03");
        CHECK(f.Run() == 130);
    }
}

TEST_CASE("a wrong password fails only that command")
{
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("test-read\r").Type("wrong1\r").Type("wrong2\r").Type("wrong3\r");
        f.Keys().Type("test-profile\r"); // the shell goes on
        CHECK(f.Run() == 0);
        CHECK(Count(f.Terminal(), "Master password for 'alice':") == 3);
        CHECK(Contains(f.fake.err.str(), "wrong password"));
        CHECK(Contains(f.fake.out.str(), "profile alice has a vault"));
    }
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        f.Keys().Type("test-read\r").Type("pass").Type("\x03");
        CHECK(f.Run() == 130); // Ctrl-C at the password prompt cancels the command
    }
}

TEST_CASE("with several profiles the REPL asks which one, unless a rule decides")
{
    {
        ReplFixture f;
        f.home.CreateProfile("alice", "password1");
        f.home.CreateProfile("bob", "password2");
        f.Keys().Type("2").Type("test-profile\r");
        CHECK(f.Run() == 0);
        CHECK(Contains(f.Terminal(), "Which profile?"));
        CHECK(Contains(f.fake.out.str(), "profile bob has a vault"));
    }
    {
        ReplFixture f({ "-u", "bob" });
        f.home.CreateProfile("alice", "password1");
        f.home.CreateProfile("bob", "password2");
        CHECK(f.Run() == 0);
        CHECK_FALSE(Contains(f.Terminal(), "Which profile?"));
        CHECK(Contains(f.Terminal(), "bob:/$")); // an empty prompt line: the screen trims its trailing space
    }
}

TEST_CASE("Ctrl-C clears the line, and an unknown $N is reported")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-write /cancelled x y").Type("\x03");
    f.Keys().Type("test-write $9 x y\r");
    f.Keys().Type("test-read\r").Type("password1\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.Terminal(), "^C"));
    CHECK(Contains(f.fake.err.str(), "no result $9"));
    CHECK(f.OnDisk("alice", "password1").Find(P("/cancelled")) == nullptr);
}

TEST_CASE("the prompt shows the profile and the current group")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-cd work\r").Type("password1\r").Type("test-read\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.Terminal(), "alice:/work$ "));
}

TEST_CASE("variables expand in later lines, complete with Tab, and are gone when the shell ends")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("set gh /work/github\r");
    f.Keys().Type("test-write $g").Type("\t").Type("note \"for $USERNAME\"\r"); // unknown: nothing runs
    f.Keys().Type("set USERNAME tony\r");
    f.Keys().Type("test-write $g").Type("\t").Type("note \"for ${USERNAME}s\"\r").Type("password1\r");
    f.Keys().Type("cd work\r").Type("cd -\r");
    CHECK(f.Run() == 0);

    CHECK(Contains(f.Terminal(), "test-write $gh note \"for ${USERNAME}s\"")); // Tab completed $gh
    CHECK(Contains(f.fake.err.str(), "no variable $USERNAME"));
    CHECK(f.OnDisk("alice", "password1").GetField(P("/work/github"), "note").value == "for tonys");
    CHECK(Count(f.Terminal(), "Master password for 'alice':") == 1);
    CHECK(Contains(f.fake.out.str(), "/\n")); // where cd - went
    CHECK(Contains(f.Terminal(), "alice:/work$ cd -"));
    CHECK(f.shell.GetSession().Variables().empty());
}

TEST_CASE("auto-lock locks an idle REPL and keeps the line typed so far")
{
    ReplFixture f({}, "auto-lock = 1\n");
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-read\r").Type("password1\r");
    f.Keys().Type("test-").Timeout(); // idle for the auto-lock time
    f.Keys().Type("read\r");          // the line goes on where it stopped
    f.Keys().Type("password1\r");     // the vault was locked: asked again
    CHECK(f.Run() == 0);
    CHECK(Contains(f.fake.err.str(), "locked after 1 minute without input"));
    CHECK(Count(f.Terminal(), "Master password for 'alice':") == 2);
    CHECK(Count(f.fake.out.str(), "$0 /work/github user=tony") == 2);
}

TEST_CASE("config changes auto-lock in the running shell")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-read\r").Type("password1\r");
    f.Keys().Type("config auto-lock 1\r");
    f.Keys().Type("test-").Timeout(); // idle: the new auto-lock applies
    f.Keys().Type("read\r").Type("password1\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.fake.err.str(), "locked after 1 minute without input"));
    CHECK(Count(f.Terminal(), "Master password for 'alice':") == 2);
    CHECK(tests::ReadFile(f.home.dir / "pash.conf") == "auto-lock = 1\n");
}

TEST_CASE("lock and unlock in the REPL")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("unlock\r").Type("password1\r").Type("lock\r").Type("test-read\r").Type("password1\r");
    CHECK(f.Run() == 0);
    CHECK(Count(f.Terminal(), "Master password for 'alice':") == 2);
    CHECK(Contains(f.fake.out.str(), "$0 /work/github"));
}

TEST_CASE("profile use switches the REPL to another profile")
{
    ReplFixture f({ "-u", "alice" });
    f.home.CreateProfile("alice", "password1");
    f.home.CreateProfile("bob", "password2");
    f.Keys().Type("profile use bob\r").Type("test-profile\r").Type("test-read\r").Type("password2\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.Terminal(), "bob:/$ "));
    CHECK(Contains(f.fake.out.str(), "profile bob"));
    CHECK(Contains(f.Terminal(), "Master password for 'bob':"));
    CHECK_FALSE(Contains(f.Terminal(), "Master password for 'alice':"));
}

TEST_CASE("the history is kept in memory, without lines that start with a space")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1");
    f.Keys().Type(" test-profile\r").Type("test-profile\r").Type("history\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.fake.out.str(), "    1  test-profile\n    2  history\n"));
    CHECK_FALSE(Contains(f.fake.out.str(), "3  "));
}

TEST_CASE("Tab completes in the REPL, vault paths once the vault is unlocked")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    // Locked: commands complete, vault paths do not, since completion never asks for the password.
    f.Keys().Type("test-wri").Type("\t").Type("/wo").Type("\t").Type("\x15");
    f.Keys().Type("unlock\r").Type("password1\r");
    // A command, then a group (no space after it), an entry inside it and one of its fields.
    f.Keys().Type("test-wri").Type("\t").Type("/wo").Type("\t").Type("gi").Type("\t").Type("us").Type("\t");
    f.Keys().Type("octocat\r");
    CHECK(f.Run() == 0);
    CHECK(Count(f.Terminal(), "Master password for 'alice':") == 1);
    CHECK(Contains(f.Terminal(), "test-write /work/github user octocat"));
    CHECK(f.OnDisk("alice", "password1").GetField(P("/work/github"), "user").value == "octocat");
}

TEST_CASE("a nested shell is scoped to an entry, offers its own commands and returns with exit")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-nested /work/github\r").Type("password1\r");
    f.Keys().Type("test-write note hi\r"); // the entry comes from the scope
    f.Keys().Type("test-profile\r");       // not offered here
    f.Keys().Type("exit\r");
    f.Keys().Type("test-profile\r"); // offered again outside
    CHECK(f.Run() == 0);

    CHECK(Contains(f.Terminal(), "nested /work/github> "));
    CHECK(Contains(f.fake.err.str(), "not available in this nested shell"));
    CHECK(Contains(f.fake.out.str(), "profile alice has a vault"));
    CHECK(f.OnDisk("alice", "password1").GetField(P("/work/github"), "note").value == "hi");
    CHECK_FALSE(f.shell.GetSession().Scope());
}

TEST_CASE("clip in a nested shell takes its entry from the scope")
{
    ClipboardFixture clipboard;
    ReplFixture f({}, {}, clipboard.Hooks());
    f.home.CreateProfile("alice", "password1", [](core::Vault& v) {
        FillWork(v);
        v.SetField(P("/work/github"), "password", "hunter2");
    });
    f.Keys().Type("test-nested /work/github\r").Type("password1\r");
    f.Keys().Type("clip\r");      // the scope's first sensitive field
    f.Keys().Type("clip user\r"); // a field of the scope, not an entry called "user"
    f.Keys().Type("exit\r");
    CHECK(f.Run() == 0);

    CHECK(clipboard.state->text == "tony");
    CHECK(clipboard.state->writes == 2);
    CHECK(Contains(f.fake.err.str(), "copied 'password' of /work/github"));
    CHECK(Contains(f.fake.err.str(), "copied 'user' of /work/github"));
    CHECK(clipboard.requests->size() == 2);
}

TEST_CASE("Ctrl-D leaves only the nested shell")
{
    ReplFixture f;
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("test-nested /work/github\r").Type("password1\r").Type("\x04").Type("test-profile\r");
    CHECK(f.Run() == 0);
    CHECK(Contains(f.fake.out.str(), "profile alice has a vault"));
}

TEST_CASE("a one-shot command can open a nested shell too")
{
    ReplFixture f({ "test-nested", "/work/github" });
    f.home.CreateProfile("alice", "password1", FillWork);
    f.Keys().Type("password1\r").Type("test-write pin 1234\r").Type("exit\r");
    CHECK(f.Run() == 0);
    CHECK(f.OnDisk("alice", "password1").GetField(P("/work/github"), "pin").value == "1234");
    CHECK_FALSE(f.shell.GetSession().IsUnlocked()); // one-shot: wiped at the end
    CHECK_FALSE(f.shell.GetSession().IsInteractive());
}

TEST_CASE("a nested shell needs a terminal")
{
    // Like a one-shot command whose output goes to a pipe: no user at a terminal.
    TestHome home;
    std::ostringstream out;
    std::ostringstream err;
    console::Console console(out, err);
    Shell shell(console);
    std::vector<std::string> args = { "pash", "--home", home.dir.Path().string(), "--no-plugins" };
    std::vector<char*> argv;
    for (std::string& arg : args)
    {
        argv.push_back(arg.data());
    }
    REQUIRE_FALSE(shell.Initialize(static_cast<int>(args.size()), argv.data()));

    const sdk::NestedShellSpec spec{ .prompt = "x> ", .scope = P("/a"), .filter = 0 };
    try
    {
        (void)shell.GetRepl().RunNested(spec);
        FAIL("expected an error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(e.Code() == sdk::ExitCode::NeedsInteraction);
    }
}
