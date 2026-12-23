#include "ShellTest.h"

#include "CommandRegistry.h"
#include "Dispatcher.h"
#include "ServicesImpl.h"
#include "SessionImpl.h"

#include "console/FakeTerminal.h"

#include <pash/console/Error.h>
#include <pash/core/Error.h>
#include <pash/core/Files.h>
#include <pash/sdk/Context.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeTerminal;

namespace
{

using RunFn = std::function<sdk::ExitCode(sdk::Context&, const sdk::Arguments&)>;

/**
 * @brief A command built from closures, so tests can see what happened inside Run().
 */
class TestCommand final : public sdk::Command
{
public:
    TestCommand(std::string name, sdk::Access access, std::uint32_t flags, RunFn run,
                std::function<void(sdk::ArgSpec&)> define = {})
        : _info{ .name = std::move(name),
                 .summary = "test",
                 .category = "Testing",
                 .aliases = {},
                 .access = access,
                 .flags = flags },
          _run(std::move(run)), _define(std::move(define))
    {
    }

    std::function<sdk::Access(const sdk::Arguments&)> required;
    std::function<std::uint32_t(const sdk::Arguments&)> extraFlags;

    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        if (_define)
        {
            _define(spec);
        }
    }

    sdk::Access Required(const sdk::Arguments& args) const override
    {
        return required ? required(args) : sdk::Access::None;
    }

    std::uint32_t Flags(const sdk::Arguments& args) const override
    {
        return extraFlags ? extraFlags(args) : 0;
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        return _run(ctx, args);
    }

private:
    sdk::CommandInfo _info;
    RunFn _run;
    std::function<void(sdk::ArgSpec&)> _define;
};

/**
 * @brief A dispatcher over a temporary home, a scripted password source and test commands.
 */
struct Fixture
{
    struct Options
    {
        bool terminal = false;    ///< A controlling terminal exists.
        bool interactive = false; ///< stdin and stdout are terminals.
        /// One-shot dispatches wipe the key, so every one of them that unlocks takes a password.
        std::vector<std::string> passwords{ "password1", "password1", "password1", "password1" };
    };

    explicit Fixture(Options options)
        : terminalOptions(options),
          console(out, err, ConsoleOptions(options.interactive), Opener(options.terminal, terminal)),
          chain(console, kShortLockTimeout), source(AddScripted(chain, options.passwords, false, 3)),
          session(home.profiles, chain, {}), dispatcher(registry, console, session, services)
    {
        home.CreateProfile("alice", "password1", [](core::Vault& v) {
            v.CreateEntry(P("/work/github"));
            v.SetField(P("/work/github"), "user", "tony");
        });
    }

    Fixture() : Fixture(Options{})
    {
    }

    static console::ConsoleOptions ConsoleOptions(bool interactive)
    {
        console::ConsoleOptions options;
        options.interactive = interactive;
        return options;
    }

    static console::TerminalOpener Opener(bool withTerminal, FakeTerminal*& raw)
    {
        if (!withTerminal)
        {
            return {};
        }
        auto holder = std::make_shared<std::unique_ptr<FakeTerminal>>(
            std::make_unique<FakeTerminal>(console::TerminalSize{ 100, 10 }));
        raw = holder->get();
        return [holder]() -> std::unique_ptr<console::Terminal> { return std::move(*holder); };
    }

    TestCommand& Add(std::string name, sdk::Access access, std::uint32_t flags, RunFn run,
                     std::function<void(sdk::ArgSpec&)> define = {})
    {
        commands.push_back(
            std::make_unique<TestCommand>(std::move(name), access, flags, std::move(run), std::move(define)));
        const CommandRegistry::AddResult result = registry.Add(*commands.back(), "tests", 0, false);
        REQUIRE(result.added);
        return *commands.back();
    }

    sdk::ExitCode Run(std::vector<std::string> args, DispatchMode mode = DispatchMode::OneShot())
    {
        return dispatcher.Dispatch(args, mode);
    }

    /// The vault as saved on disk, read with a separate store.
    core::Vault OnDisk() const
    {
        const core::VaultStore store = home.profiles.StoreFor("alice");
        const core::FileLock lock = store.Lock(core::LockMode::Shared, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString("password1"));
        return vault.GetVault();
    }

    std::string Errors() const
    {
        return err.str();
    }

    Options terminalOptions;
    TestHome home;
    std::ostringstream out;
    std::ostringstream err;
    FakeTerminal* terminal = nullptr;
    console::Console console;
    UnlockChain chain;
    ScriptedSource& source;
    SessionImpl session;
    ServicesImpl services;
    CommandRegistry registry;
    std::vector<std::unique_ptr<TestCommand>> commands;
    Dispatcher dispatcher;
};

RunFn Returns(sdk::ExitCode code)
{
    return [code](sdk::Context&, const sdk::Arguments&) { return code; };
}

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("each access level grants exactly what it says")
{
    Fixture f;
    sdk::Access granted = sdk::Access::None;
    const RunFn probe = [&](sdk::Context& ctx, const sdk::Arguments&) {
        granted = ctx.Granted();
        if (granted >= sdk::Access::Profile)
        {
            CHECK(ctx.GetProfile().name == "alice");
        }
        if (granted >= sdk::Access::Read)
        {
            CHECK(ctx.GetVault().Find(P("/work/github")) != nullptr);
        }
        if (granted == sdk::Access::Write)
        {
            CHECK_NOTHROW((void)ctx.EditVault());
        }
        return sdk::ExitCode::Ok;
    };
    f.Add("none", sdk::Access::None, 0, probe);
    f.Add("profile", sdk::Access::Profile, 0, probe);
    f.Add("read", sdk::Access::Read, 0, probe);
    f.Add("write", sdk::Access::Write, 0, probe);

    CHECK(f.Run({ "none" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::None);
    CHECK(f.Run({ "profile" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::Profile);
    CHECK(f.source.requests.empty()); // Profile never asks for the password
    CHECK(f.Run({ "read" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::Read);
    CHECK(f.Run({ "write" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::Write);
}

TEST_CASE("asking for more than was declared is reported as a plugin bug")
{
    Fixture f;
    f.Add("greedy", sdk::Access::Read, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        (void)ctx.EditVault();
        return sdk::ExitCode::Ok;
    });
    f.Add("nosy", sdk::Access::None, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        (void)ctx.GetProfile();
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "greedy" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "internal error: plugin 'tests' declared access read but requested write"));
    CHECK(f.Run({ "nosy" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "declared access none but requested profile"));
}

TEST_CASE("Required() raises the access level after parsing")
{
    Fixture f;
    sdk::Access granted = sdk::Access::None;
    TestCommand& command = f.Add(
        "gen", sdk::Access::None, 0,
        [&](sdk::Context& ctx, const sdk::Arguments&) {
            granted = ctx.Granted();
            return sdk::ExitCode::Ok;
        },
        [](sdk::ArgSpec& spec) { spec.Flag("set", "--set", "Store it"); });
    command.required = [](const sdk::Arguments& args) {
        return args.Flag("set") ? sdk::Access::Write : sdk::Access::None;
    };
    CHECK(f.Run({ "gen" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::None);
    CHECK(f.Run({ "gen", "--set" }) == sdk::ExitCode::Ok);
    CHECK(granted == sdk::Access::Write);
}

TEST_CASE("a successful write is saved; a write that changes nothing is not")
{
    Fixture f;
    f.Add("set", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().SetField(P("/work/github"), "user", "octocat");
        return sdk::ExitCode::Ok;
    });
    const auto generation = [&] { return f.home.profiles.StoreFor("alice").Inspect().header.generation; };

    const auto before = generation();
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetField(P("/work/github"), "user").value == "octocat");
    const auto after = generation();
    CHECK(after != before);

    // The same value again is not a change, so nothing is written.
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Ok);
    CHECK(generation() == after);
}

TEST_CASE("a failed write is rolled back, in memory and on disk")
{
    Fixture f;
    f.Add("fail", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().CreateEntry(P("/half/done"));
        return sdk::ExitCode::Error;
    });
    f.Add("throw", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) -> sdk::ExitCode {
        ctx.EditVault().CreateEntry(P("/half/done"));
        throw std::runtime_error("boom");
    });
    f.Add("missing", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) -> sdk::ExitCode {
        ctx.EditVault().CreateEntry(P("/half/done"));
        ctx.EditVault().Remove(P("/no/such/thing"));
        return sdk::ExitCode::Ok;
    });

    // In the REPL the vault stays in memory, so a rollback that missed it would show there.
    CHECK(f.Run({ "fail" }, DispatchMode::Repl()) == sdk::ExitCode::Error);
    CHECK(f.session.VaultView()->Find(P("/half")) == nullptr);
    CHECK(f.Run({ "throw" }, DispatchMode::Repl()) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "internal error in plugin 'tests': boom"));
    CHECK(f.session.VaultView()->Find(P("/half")) == nullptr);
    CHECK(f.Run({ "missing" }, DispatchMode::Repl()) == sdk::ExitCode::Error);
    CHECK_FALSE(Contains(f.Errors(), "internal error in plugin 'tests': no"));
    CHECK(f.session.VaultView()->Find(P("/half")) == nullptr);
    CHECK(f.OnDisk().Find(P("/half")) == nullptr);
}

TEST_CASE("a vault replaced behind pash's back is a conflict, and nothing is kept")
{
    Fixture f;
    const std::filesystem::path database = f.home.profiles.StoreFor("alice").DatabaseFile();
    const std::vector<std::byte> original = core::ReadFile(database, 1 << 20);
    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.CreateEntry(P("/other")); });

    f.Add("set", sdk::Access::Write, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().CreateEntry(P("/mine"));
        // Like a manual `git checkout`: the file changes without the lock.
        core::WriteFileAtomically(database, original);
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "set" }, DispatchMode::Repl()) == sdk::ExitCode::Busy);
    CHECK(f.session.VaultView()->Find(P("/mine")) == nullptr);
    CHECK(f.OnDisk().Find(P("/mine")) == nullptr);
}

TEST_CASE("a vault locked by another process makes the command busy")
{
    Fixture f;
    f.Add("set", sdk::Access::Write, 0, Returns(sdk::ExitCode::Ok));
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
    const core::FileLock held = f.home.profiles.StoreFor("alice").Lock(core::LockMode::Shared, kShortLockTimeout);
    CHECK(f.Run({ "show" }) == sdk::ExitCode::Ok); // readers share
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Busy);
}

TEST_CASE("one-shot dispatches wipe the session; REPL dispatches keep it")
{
    Fixture f;
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
    CHECK(f.Run({ "show" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(f.session.IsUnlocked());
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.session.IsUnlocked());
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.source.requests.size() == 2);
}

TEST_CASE("a command that asks for the lock gets it once it ends, after its transaction")
{
    Fixture f;
    f.Add("idle", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) -> sdk::ExitCode {
        ctx.EditVault().CreateEntry(P("/half/done"));
        ctx.GetSession().RequestLock();
        throw sdk::Error(sdk::ExitCode::Error, "gave up waiting");
    });
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));

    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    REQUIRE(f.session.IsUnlocked());
    CHECK(f.Run({ "idle" }, DispatchMode::Repl()) == sdk::ExitCode::Error);
    CHECK_FALSE(f.session.IsUnlocked());
    CHECK(Contains(f.Errors(), "pash: idle: gave up waiting"));
    CHECK(Contains(f.Errors(), "pash: locked without input")); // no shell here to say after how long
    CHECK(f.OnDisk().Find(P("/half")) == nullptr);

    // The request is used up: the next command unlocks and stays unlocked.
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.session.IsUnlocked());
}

TEST_CASE("Reauth asks for the password even when the vault is unlocked")
{
    Fixture f;
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
    f.Add("passwd", sdk::Access::Write, sdk::CommandFlag::Reauth, Returns(sdk::ExitCode::Ok));
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "passwd" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    REQUIRE(f.source.requests.size() == 2);
    CHECK(f.source.requests[1].purpose == PasswordPurpose::Reauth);
}

TEST_CASE("wrong passwords and missing ones have their own exit codes")
{
    {
        Fixture f({ .passwords = { "nope1", "nope2", "nope3" } });
        f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
        CHECK(f.Run({ "show" }) == sdk::ExitCode::AuthFailed);
        CHECK(Contains(f.Errors(), "wrong password"));
    }
    {
        Fixture f({ .passwords = {} });
        f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
        CHECK(f.Run({ "show" }) == sdk::ExitCode::NeedsInteraction);
    }
}

TEST_CASE("--help and usage errors never ask for a password")
{
    Fixture f;
    f.Add("set", sdk::Access::Write, 0, Returns(sdk::ExitCode::Ok),
          [](sdk::ArgSpec& spec) { spec.Positional("entry", "Entry").Required(); });
    CHECK(f.Run({ "set", "--help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.out.str(), "pash set"));
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "set", "--bogus", "x" }) == sdk::ExitCode::Usage);
    CHECK(f.source.requests.empty());
}

TEST_CASE("destructive commands are confirmed first, or need --yes")
{
    SUBCASE("without a terminal or --yes")
    {
        Fixture f;
        bool ran = false;
        f.Add("rm", sdk::Access::Write, sdk::CommandFlag::Destructive, [&](sdk::Context&, const sdk::Arguments&) {
            ran = true;
            return sdk::ExitCode::Ok;
        });
        CHECK(f.Run({ "rm" }) == sdk::ExitCode::NeedsInteraction);
        CHECK(Contains(f.Errors(), "--yes"));
        CHECK_FALSE(ran);
        CHECK(f.source.requests.empty());
    }
    SUBCASE("with --yes")
    {
        Fixture f;
        f.Add("rm", sdk::Access::None, sdk::CommandFlag::Destructive, Returns(sdk::ExitCode::Ok));
        f.dispatcher.SetAssumeYes(true);
        CHECK(f.Run({ "rm" }) == sdk::ExitCode::Ok);
    }
    SUBCASE("on a terminal")
    {
        Fixture f({ .terminal = true });
        int runs = 0;
        f.Add(
            "rm", sdk::Access::None, sdk::CommandFlag::Destructive,
            [&](sdk::Context&, const sdk::Arguments&) {
                ++runs;
                return sdk::ExitCode::Ok;
            },
            [](sdk::ArgSpec& spec) { spec.Positional("path", "Path"); });
        f.terminal->Type("n");
        CHECK(f.Run({ "rm", "/old" }) == sdk::ExitCode::Error);
        CHECK(Contains(f.Errors(), "cancelled"));
        CHECK(Contains(f.terminal->output, "Run 'rm /old'? It cannot be undone."));
        f.terminal->Type("y");
        CHECK(f.Run({ "rm", "/old" }) == sdk::ExitCode::Ok);
        CHECK(runs == 1);
    }
    SUBCASE("only with some arguments, through Flags()")
    {
        Fixture f;
        TestCommand& command = f.Add("export", sdk::Access::None, 0, Returns(sdk::ExitCode::Ok),
                                     [](sdk::ArgSpec& spec) { spec.Flag("plain", "--plain", "Unencrypted"); });
        command.extraFlags = [](const sdk::Arguments& args) {
            return args.Flag("plain") ? std::uint32_t{ sdk::CommandFlag::Destructive } : 0u;
        };
        CHECK(f.Run({ "export" }) == sdk::ExitCode::Ok);
        CHECK(f.Run({ "export", "--plain" }) == sdk::ExitCode::NeedsInteraction);
    }
}

TEST_CASE("Context::Confirm honours --yes and needs a terminal otherwise")
{
    Fixture f;
    bool answer = false;
    f.Add("ask", sdk::Access::None, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        answer = ctx.Confirm("Sure?");
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "ask" }) == sdk::ExitCode::NeedsInteraction);
    f.dispatcher.SetAssumeYes(true);
    CHECK(f.Run({ "ask" }) == sdk::ExitCode::Ok);
    CHECK(answer);
}

TEST_CASE("ReplOnly and Interactive depend on the mode and the terminal")
{
    Fixture f;
    f.Add("cd", sdk::Access::None, sdk::CommandFlag::ReplOnly, Returns(sdk::ExitCode::Ok));
    f.Add("edit", sdk::Access::None, sdk::CommandFlag::Interactive, Returns(sdk::ExitCode::Ok));
    CHECK(f.Run({ "cd" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Errors(), "only available in the interactive shell"));
    CHECK(f.Run({ "cd" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit" }) == sdk::ExitCode::NeedsInteraction);

    Fixture tty({ .terminal = true, .interactive = true });
    tty.Add("edit", sdk::Access::None, sdk::CommandFlag::Interactive, Returns(sdk::ExitCode::Ok));
    CHECK(tty.Run({ "edit" }) == sdk::ExitCode::Ok);
}

TEST_CASE("a nested shell offers only the commands that carry its filter")
{
    Fixture f;
    f.Add("set", sdk::Access::None, sdk::CommandFlag::EntryScoped, Returns(sdk::ExitCode::Ok));
    f.Add("ls", sdk::Access::None, 0, Returns(sdk::ExitCode::Ok));
    const DispatchMode nested = DispatchMode::Nested(sdk::CommandFlag::EntryScoped);
    CHECK(f.Run({ "set" }, nested) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "ls" }, nested) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Errors(), "not available in this nested shell"));
    CHECK(Dispatcher::Offered(*f.registry.Find("set"), nested));
    CHECK_FALSE(Dispatcher::Offered(*f.registry.Find("ls"), nested));
    CHECK(Dispatcher::Offered(*f.registry.Find("ls"), DispatchMode::Repl()));
}

TEST_CASE("RunNested releases the caller's lock and retires its vault")
{
    Fixture f;
    bool lockFreeInside = false;
    f.services.SetNestedRunner([&](const sdk::NestedShellSpec& spec) {
        CHECK(spec.scope == P("/work/github"));
        // A nested write needs the exclusive lock, which the caller's shared lock would block.
        lockFreeInside =
            f.home.profiles.StoreFor("alice").Lock(core::LockMode::Exclusive, std::chrono::milliseconds(0)).Held();
        return sdk::ExitCode::Ok;
    });
    f.Add("edit", sdk::Access::Read, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        (void)ctx.GetVault();
        const sdk::ExitCode code = ctx.GetServices().RunNested(
            { .prompt = "edit> ", .scope = P("/work/github"), .filter = sdk::CommandFlag::EntryScoped });
        CHECK_THROWS_AS((void)ctx.GetVault(), std::logic_error);
        return code;
    });
    f.Add("bad-edit", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        return ctx.GetServices().RunNested({ .prompt = "edit> ", .scope = P("/x"), .filter = 0 });
    });

    CHECK(f.Run({ "edit" }) == sdk::ExitCode::Ok);
    CHECK(lockFreeInside);
    CHECK(f.Run({ "bad-edit" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "write access"));
}

TEST_CASE("services without a provider say so")
{
    Fixture f;
    f.Add("copy", sdk::Access::None, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        (void)ctx.GetServices().GetClipboard();
        return sdk::ExitCode::Ok;
    });
    f.Add("nest", sdk::Access::None, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        return ctx.GetServices().RunNested({ .prompt = "> ", .scope = {}, .filter = 0 });
    });
    CHECK(f.Run({ "copy" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "no clipboard is available"));
    CHECK(f.Run({ "nest" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "nested shells are not available"));
}

TEST_CASE("a reload in the interactive shell is announced, and so is a vanished current group")
{
    Fixture f;
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    f.session.SetCwd(P("/work"));
    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.Remove(P("/work"), true); });
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Errors(), "the vault changed on disk and was reloaded"));
    CHECK(Contains(f.Errors(), "the current group is gone; now in /"));
}

TEST_CASE("after a write that removes the current group, the session moves up and says so")
{
    Fixture f;
    f.Add("show", sdk::Access::Read, 0, Returns(sdk::ExitCode::Ok));
    f.Add("rmwork", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().Remove(P("/work"), true);
        return sdk::ExitCode::Ok;
    });
    f.Add("failwork", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().Remove(P("/work"), true);
        return sdk::ExitCode::Error;
    });
    CHECK(f.Run({ "show" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    f.session.SetCwd(P("/work"));
    f.session.SetPathResults({ P("/work/github"), P("/") });

    // Rolled back: nothing moves.
    CHECK(f.Run({ "failwork" }, DispatchMode::Repl()) == sdk::ExitCode::Error);
    CHECK(f.session.Cwd() == P("/work"));
    CHECK(f.session.Result(0) == "/work/github");

    CHECK(f.Run({ "rmwork" }, DispatchMode::Repl()) == sdk::ExitCode::Ok);
    CHECK(f.session.Cwd() == core::VaultPath());
    CHECK(Contains(f.Errors(), "the current group is gone; now in /"));
    CHECK(f.session.ResultGone(0));
    CHECK(f.session.Result(1) == "/");
}

TEST_CASE("errors keep their codes and hints across the boundary")
{
    Fixture f;
    f.Add("sdk", sdk::Access::None, 0, [](sdk::Context&, const sdk::Arguments&) -> sdk::ExitCode {
        throw sdk::Error(sdk::ExitCode::Busy, "try later", "wait a bit");
    });
    f.Add("interrupted", sdk::Access::None, 0,
          [](sdk::Context&, const sdk::Arguments&) -> sdk::ExitCode { throw console::InterruptedError(); });
    CHECK(f.Run({ "sdk" }) == sdk::ExitCode::Busy);
    CHECK(Contains(f.Errors(), "pash: sdk: try later"));
    CHECK(Contains(f.Errors(), "hint: wait a bit"));
    CHECK(f.Run({ "interrupted" }) == sdk::ExitCode::Interrupted);
    CHECK(f.Run({ "unknown" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({}) == sdk::ExitCode::Usage);
}

TEST_CASE("AfterSave runs once the vault is saved, still under the lock, and only after a success")
{
    Fixture f;
    const core::VaultStore store = f.home.profiles.StoreFor("alice");
    const auto generation = [&] { return store.Inspect().header.generation; };
    std::vector<std::string> events;
    bool expectSaved = true;
    f.Add("set", sdk::Access::Write, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().SetField(P("/work/github"), "user", "octocat");
        const auto before = generation();
        ctx.AfterSave([&, before] {
            events.push_back("after");
            CHECK((generation() != before) == expectSaved); // saved already, when there was something to save
            CHECK_THROWS_AS((void)store.Lock(core::LockMode::Shared, kShortLockTimeout), core::BusyError);
            CHECK(ctx.GetVault().GetField(P("/work/github"), "user").value == "octocat");
            CHECK_THROWS_AS((void)ctx.EditVault(), std::logic_error);
        });
        ctx.AfterSave([&] { events.push_back("second"); });
        events.push_back("run");
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Ok);
    CHECK(events == std::vector<std::string>{ "run", "after", "second" });

    // Nothing to save: it runs all the same.
    events.clear();
    expectSaved = false;
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Ok);
    CHECK(events == std::vector<std::string>{ "run", "after", "second" });
}

TEST_CASE("AfterSave actions are dropped when the command or the save fails")
{
    Fixture f;
    bool ran = false;
    const auto later = [&](sdk::Context& ctx) {
        ctx.EditVault().CreateEntry(P("/half/done"));
        ctx.AfterSave([&] { ran = true; });
    };
    f.Add("fail", sdk::Access::Write, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        later(ctx);
        return sdk::ExitCode::Error;
    });
    f.Add("throw", sdk::Access::Write, 0, [&](sdk::Context& ctx, const sdk::Arguments&) -> sdk::ExitCode {
        later(ctx);
        throw sdk::Error(sdk::ExitCode::Error, "no");
    });
    const std::filesystem::path database = f.home.profiles.StoreFor("alice").DatabaseFile();
    const std::vector<std::byte> original = core::ReadFile(database, 1 << 20);
    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.CreateEntry(P("/other")); });
    f.Add("conflict", sdk::Access::Write, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        later(ctx);
        core::WriteFileAtomically(database, original); // replaced without the lock: the save is refused
        return sdk::ExitCode::Ok;
    });

    CHECK(f.Run({ "fail" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "throw" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "conflict" }) == sdk::ExitCode::Busy);
    CHECK_FALSE(ran);
    CHECK(f.OnDisk().Find(P("/half")) == nullptr);
}

TEST_CASE("an AfterSave action that fails fails the command, and the vault stays saved")
{
    Fixture f;
    f.Add("set", sdk::Access::Write, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.EditVault().SetField(P("/work/github"), "user", "octocat");
        ctx.AfterSave([] { throw sdk::Error(sdk::ExitCode::Busy, "the vault was saved, but the next step failed"); });
        return sdk::ExitCode::Ok;
    });
    f.Add("show", sdk::Access::Read, 0, [](sdk::Context& ctx, const sdk::Arguments&) {
        ctx.AfterSave([] {});
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "set" }) == sdk::ExitCode::Busy);
    CHECK(Contains(f.Errors(), "pash: set: the vault was saved, but the next step failed"));
    CHECK(f.OnDisk().GetField(P("/work/github"), "user").value == "octocat");

    // Only a command with write access saves, so only one may wait for the save.
    CHECK(f.Run({ "show" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "declared access read but requested write"));
}

TEST_CASE("OpenVaultCopy uses the vault's key, or keys it opened before, and asks only when it must")
{
    Fixture f;
    const core::VaultStore store = f.home.profiles.StoreFor("alice");
    const std::vector<std::byte> sameSalt = core::ReadFile(store.DatabaseFile(), core::kMaxVaultFileSize);
    {
        // The same password set anew: the old copy has another salt.
        const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString("password1"));
        vault.GetVault().CreateEntry(P("/newer"));
        (void)store.ChangePassword(lock, vault, algo::SecureString("password1"));
    }
    const std::vector<std::byte> current = core::ReadFile(store.DatabaseFile(), core::kMaxVaultFileSize);

    f.Add("copies", sdk::Access::Read, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        const std::size_t asked = f.source.requests.size();
        const sdk::VaultCopy mine = ctx.OpenVaultCopy(current, "origin/main");
        CHECK(f.source.requests.size() == asked); // the vault's own key
        CHECK(mine.currentPassword);
        CHECK(mine.vault.Find(P("/newer")) != nullptr);

        const sdk::VaultCopy older = ctx.OpenVaultCopy(sameSalt, "origin/main");
        REQUIRE(f.source.requests.size() == asked + 1);
        CHECK(f.source.requests.back().purpose == PasswordPurpose::Copy);
        CHECK(older.currentPassword);
        CHECK(older.vault.Find(P("/newer")) == nullptr);
        CHECK(older.header.salt != mine.header.salt);

        (void)ctx.OpenVaultCopy(sameSalt, "the last sync");
        CHECK(f.source.requests.size() == asked + 1); // that copy's key, kept for this command
        return sdk::ExitCode::Ok;
    });
    f.Add("profile-only", sdk::Access::Profile, 0, [&](sdk::Context& ctx, const sdk::Arguments&) {
        (void)ctx.OpenVaultCopy(current, "origin/main");
        return sdk::ExitCode::Ok;
    });
    CHECK(f.Run({ "copies" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "profile-only" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Errors(), "declared access profile but requested read"));
}
