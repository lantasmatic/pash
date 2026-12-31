#include "ShellTest.h"

#include "BuildConfig.h"
#include "Config.h"
#include "SessionImpl.h"
#include "Shell.h"
#include "update/Package.h"

#include "console/FakeTerminal.h"

#include <pash/console/History.h>
#include <pash/console/Secret.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>
#include <pash/sdk/Version.h>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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
        : fake({ 100, 20 }, false, terminal), shell(fake.console, home.WithUserHome(std::move(hooks)))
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

    sdk::ExitCode Repl(std::string command)
    {
        shell.GetSession().SetInteractive(true);
        return Run(Tokenize(command, shell.GetSession().LineExpansions()), DispatchMode::Repl());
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
        CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
        CHECK(f.Repl("profile delete alice") == sdk::ExitCode::Ok);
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
    CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
    CHECK(f.Repl("profile rename alice carol") == sdk::ExitCode::Ok);
    CHECK(f.home.profiles.Find("carol"));
    CHECK_FALSE(f.home.profiles.Find("alice"));
    CHECK(f.shell.GetSession().CurrentProfile() == "carol");
    CHECK(f.Repl("unlock") == sdk::ExitCode::Ok); // still unlocked, no new password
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
        CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
        CHECK(f.Repl("profile passwd") == sdk::ExitCode::Ok);
        CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
        CHECK(f.source->requests.size() == 3);
    }
}

TEST_CASE("profile use switches the interactive shell only")
{
    ShellFixture f;
    f.home.CreateProfile("alice", "password1");
    f.home.CreateProfile("bob", "password1");
    CHECK(f.Run({ "profile", "use", "bob" }) == sdk::ExitCode::Usage);
    CHECK(f.Repl("profile use bob") == sdk::ExitCode::Ok);
    CHECK(f.shell.GetSession().CurrentProfile() == "bob");
    CHECK(f.Repl("profile use nobody") == sdk::ExitCode::Error);
    CHECK(f.shell.GetSession().CurrentProfile() == "bob");
}

TEST_CASE("lock and unlock")
{
    ShellFixture f({ "password1", "password1" });
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Run({ "lock" }) == sdk::ExitCode::Usage);
    CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
    CHECK(f.shell.GetSession().IsUnlocked());
    CHECK(Contains(f.Err(), "unlocked 'alice'"));
    CHECK(f.Repl("lock") == sdk::ExitCode::Ok);
    CHECK_FALSE(f.shell.GetSession().IsUnlocked());
    CHECK(Contains(f.Err(), "locked; the next vault command asks for the master password"));
    CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
    CHECK(f.source->requests.size() == 2);
}

TEST_CASE("exit asks the interactive shell to stop, with a status")
{
    ShellFixture f;
    CHECK(f.Run({ "exit" }) == sdk::ExitCode::Usage);
    CHECK_FALSE(f.shell.TakeExitRequest());
    CHECK(f.Repl("exit") == sdk::ExitCode::Ok);
    CHECK(f.shell.TakeExitRequest() == 0);
    CHECK_FALSE(f.shell.TakeExitRequest());
    CHECK(f.Repl("quit 3") == sdk::ExitCode::Ok);
    CHECK(f.shell.TakeExitRequest() == 3);
    CHECK(f.Repl("q 256") == sdk::ExitCode::Usage);
}

TEST_CASE("history lists and forgets the lines of the interactive shell")
{
    ShellFixture f;
    CHECK(f.Repl("history") == sdk::ExitCode::Error);

    console::History history;
    history.Add("ls /work");
    history.Add("cat \x1b[31mred");
    f.shell.SetHistory(&history);
    CHECK(f.Repl("history") == sdk::ExitCode::Ok);
    CHECK(f.Out() == "    1  ls /work\n    2  cat ^[[31mred\n");
    CHECK(f.Repl("history -c") == sdk::ExitCode::Ok);
    CHECK(history.Empty());
    f.shell.SetHistory(nullptr);
}

TEST_CASE("clear erases the screen and the scrollback")
{
    ShellFixture f({}, {}, true);
    CHECK(f.Repl("cls") == sdk::ExitCode::Ok);
    CHECK(Contains(f.fake.Fake().output, "\x1b[2J"));
    CHECK(Contains(f.fake.Fake().output, "\x1b[3J"));
}

TEST_CASE("plugins fits each library path to the current terminal width")
{
    TestHome home;
    const auto directory = home.dir.Path() / u8"插件";
    std::filesystem::create_directory(directory);
    tests::WriteFile(home.dir / ".pash.conf", "default-home = ~\ncolor = never\ndisabled-plugins = a, longer\n");
    const auto candidate = [&](const std::string& name) {
        const auto file = directory / (name + PASH_PLUGIN_SUFFIX);
        tests::WriteFile(file, "");
        const auto path = std::filesystem::canonical(file).u8string();
        return std::string(path.begin(), path.end());
    };
    const std::string shortPath = candidate("a");
    const std::string longPath = candidate("longer");
    const std::string shortRow = "disabled  a         -";
    const std::string longRow = "disabled  longer    -";
    const std::string inlineGap(9, ' ');
    const std::string wrappedGap = "\n          ";
    const auto exact = console::DisplayWidth(shortRow + inlineGap + shortPath);
    const auto size = [](std::size_t columns) {
        return console::TerminalSize{ static_cast<std::uint16_t>(columns), 20 };
    };

    for (const bool outIsTerminal : { true, false })
    {
        CAPTURE(outIsTerminal);
        FakeConsole fake(size(exact + 100), false, true, outIsTerminal);
        ShellHooks hooks;
        hooks.bundledPluginDir = directory;
        Shell shell(fake.console, home.WithUserHome(hooks));
        std::string program = "pash";
        char* argv[] = { program.data(), nullptr };
        REQUIRE_FALSE(shell.Initialize(1, argv));
        const auto check = [&](const std::string& shortGap, const std::string& longGap) {
            fake.out.str({});
            REQUIRE(shell.GetDispatcher().Dispatch({ "plugins" }, DispatchMode::OneShot()) == sdk::ExitCode::Ok);
            CHECK(Contains(fake.out.str(), "  (built-in)\n"));
            CHECK(
                Contains(fake.out.str(), shortRow + shortGap + shortPath + "\n          disabled by configuration\n"));
            CHECK(Contains(fake.out.str(), longRow + longGap + longPath + "\n          disabled by configuration\n"));
        };
        if (!outIsTerminal)
        {
            check(wrappedGap, wrappedGap);
            continue;
        }
        check(inlineGap, inlineGap);
        fake.Fake().ResizeTo(size(exact)).ReadKey(std::nullopt);
        check(inlineGap, wrappedGap);
        fake.Fake().ResizeTo(size(exact - 1)).ReadKey(std::nullopt);
        check(wrappedGap, wrappedGap);
    }
}

TEST_CASE("help knows where it runs")
{
    ShellFixture f;
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "Usage: pash [OPTIONS] COMMAND [ARGS...]"));
    CHECK(Contains(f.Out(), "(exit)"));
    CHECK(Contains(f.Out(), "(unlock)"));
    CHECK_FALSE(Contains(f.Out(), "quit")); // names only

    f.ClearOutput();
    CHECK(f.Repl("help") == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "  exit "));
    CHECK_FALSE(Contains(f.Out(), "(exit)"));

    f.ClearOutput();
    const DispatchMode nested = DispatchMode::Nested(sdk::CommandFlag::EntryScoped);
    CHECK(f.Run({ "help" }, nested) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "Commands of this nested shell"));
    CHECK(Contains(f.Out(), "exit"));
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

TEST_CASE("help, version and diagnostics highlight links on their own streams")
{
    constexpr auto depth = console::ColorDepth::Basic;
    ShellFixture f;
    f.fake.console.SetColors(depth, depth, depth);
    const auto docs = console::Paint("https://lantasmatic.github.io/pash/", console::styles::Link, depth);
    const auto repo = console::Paint("https://github.com/" PASH_GITHUB_REPOSITORY, console::styles::Link, depth);
    REQUIRE(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), docs));
    f.ClearOutput();
    REQUIRE(f.Run({ "version" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), repo));
    f.shell.GetDispatcher().Report("update", "manual download", Shell::kDocumentationHint);
    CHECK(Contains(f.Err(), docs));

    for (std::string flag : { "--help", "--version" })
    {
        FakeConsole fake;
        Shell shell(fake.console);
        std::string program = "pash", color = "--color", always = "always";
        char* argv[] = { program.data(), color.data(), always.data(), flag.data(), nullptr };
        REQUIRE(shell.Initialize(4, argv) == 0);
        CHECK(Contains(fake.out.str(), flag == "--help" ? docs : repo));
    }
}

TEST_CASE("issue gives a public reporting guide without a profile or terminal")
{
    ShellFixture f;
    constexpr std::string_view bug = "https://github.com/" PASH_GITHUB_REPOSITORY "/issues/new?template=bug_report.yml";
    constexpr std::string_view feature =
        "https://github.com/" PASH_GITHUB_REPOSITORY "/issues/new?template=feature_request.yml";
    REQUIRE(f.Run({ "issue" }) == sdk::ExitCode::Ok);
    const std::string guide = f.Out();
    CHECK(Contains(guide, "made-up data"));
    CHECK(Contains(guide, "pash --config ./test.conf --home ./test-data"));
    CHECK(Contains(guide, "steps to reproduce"));
    CHECK(Contains(guide, "pash --version"));
    CHECK(Contains(guide, "Never share passwords"));
    CHECK(guide.find("Report a bug") < guide.find(bug));
    CHECK(guide.find(bug) < guide.find("Suggest a feature"));
    CHECK(guide.find("Suggest a feature") < guide.find(feature));
    CHECK(guide.ends_with(std::string(feature) + "\n"));
    CHECK(guide == console::StripEscapes(guide));
    CHECK(f.Err().empty());

    f.ClearOutput();
    constexpr auto depth = console::ColorDepth::Basic;
    f.fake.console.SetColors(depth, depth, depth);
    REQUIRE(f.Repl("issue") == sdk::ExitCode::Ok);
    CHECK(console::StripEscapes(f.Out()) == guide);
    CHECK(Contains(f.Out(), console::Paint(bug, console::styles::Link, depth)));
    CHECK(Contains(f.Out(), console::Paint(feature, console::styles::Link, depth)));
    CHECK(f.source->requests.empty());
}

TEST_CASE("issue supports command help and rejects extra arguments")
{
    ShellFixture f;
    REQUIRE(f.Run({ "help", "issue" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "report a bug or suggest a feature on GitHub"));
    f.ClearOutput();
    REQUIRE(f.Run({ "issue", "--help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "report a bug or suggest a feature on GitHub"));
    CHECK(f.Run({ "issue", "extra" }) == sdk::ExitCode::Usage);
}

TEST_CASE("version lists all bundled libraries with their versions")
{
    const std::string text = Shell::VersionText();
    CHECK(text.ends_with("https://github.com/" PASH_GITHUB_REPOSITORY));
    for (const std::string_view name :
         { "cloader ", "CLI11 ", "tinyxml2 ", "Monocypher ", "nlohmann/json ", "PicoSHA2 " })
    {
        CAPTURE(name);
        const std::size_t pos = text.find(name);
        REQUIRE(pos != std::string::npos);
        const std::size_t start = pos + name.size();
        CHECK(text.find_first_of("0123456789", start) == start);
    }
}

TEST_CASE("version shows the author and the copyright, and help does not")
{
    CHECK(Shell::VersionText().starts_with("pash " PASH_VERSION " " PASH_COPYRIGHT "\n"));

    ShellFixture f;
    CHECK(f.Run({ "version" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == Shell::VersionText() + "\n");

    f.ClearOutput();
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Out(), "Copyright"));

    f.ClearOutput();
    CHECK(f.Repl("help") == sdk::ExitCode::Ok);
    CHECK(f.Out().ends_with("https://lantasmatic.github.io/pash/\n"));
    CHECK_FALSE(Contains(f.Out(), "Copyright"));

    f.ClearOutput();
    CHECK(f.Run({ "help" }, DispatchMode::Nested(sdk::CommandFlag::EntryScoped)) == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Out(), "Copyright"));
}

TEST_CASE("help lists names only, in columns that line up across headings")
{
    // 80 columns, as output is not a terminal, and no color, so symbols mark the names. No profile: nothing that
    // needs one can run, and nothing asks for the master password.
    ShellFixture f;
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "Usage: pash [OPTIONS] COMMAND [ARGS...]\n"
                     "\n"
                     "Navigation:\n"
                     "  (cd)        (pwd)\n"
                     "\n"
                     "Secrets:\n"
                     "  clip\n"
                     "\n"
                     "Profiles:\n"
                     "  (passwd)    profile\n"
                     "\n"
                     "Shell:\n"
                     "  (clear)     (exit)      (history)   plugins     (unset)\n"
                     "  completion  (flush)     issue       (set)       update\n"
                     "  config      help        (lock)      (unlock)    version\n"
                     "\n"
                     "(name) not available here\n"
                     "Run 'pash help COMMAND' for the usage of a command, and 'pash --help' for global options.\n"
                     "\nRead the documentation at https://lantasmatic.github.io/pash/\n");
}

TEST_CASE("help marks what asks for the master password, until the vault is unlocked")
{
    ShellFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Repl("help") == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "\nNavigation:\n  cd*         pwd\n"));
    CHECK(Contains(f.Out(), "  config      help        lock        unlock*     version\n"));
    CHECK(Contains(f.Out(), "  passwd*     profile\n"));
    CHECK(Contains(f.Out(), "\n* asks for the master password\nRun 'help COMMAND'"));
    CHECK_FALSE(Contains(f.Out(), "not available here"));
    CHECK(f.source->requests.empty()); // help never asks

    CHECK(f.Repl("unlock") == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Repl("help") == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "\nNavigation:\n  cd          pwd\n"));
    CHECK(Contains(f.Out(), " unlock "));
    CHECK(Contains(f.Out(), "  passwd*     profile\n")); // passwd always asks for the current password
    CHECK(Contains(f.Out(), "\n* asks for the master password\n"));
}

TEST_CASE("with color, help colors the names and shows no symbols")
{
    ShellFixture f({}, { "--color", "always" });
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    const console::ColorDepth depth = console::ColorOf(f.fake.out);
    REQUIRE(depth != console::ColorDepth::None);
    const std::string out = f.Out();
    CHECK(Contains(out, console::Paint("exit", console::styles::Muted, depth)));
    CHECK(Contains(out, console::Paint("passwd", console::Style().Fg(console::color::Yellow), depth)));
    CHECK(Contains(out, ": asks for the master password"));
    CHECK(Contains(out, ": not available here"));
    CHECK_FALSE(Contains(out, "(exit)"));
    CHECK_FALSE(Contains(out, "*"));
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

    CHECK(f.Run({ "clip", "--entry", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "hunter2");
    CHECK(Contains(f.Err(), "copied 'password' of /work/github; the clipboard is cleared in 30 s"));
    REQUIRE(clipboard.requests->size() == 1);
    CHECK(clipboard.requests->at(0).delay == std::chrono::seconds(30));

    CHECK(f.Run({ "copy", "--entry", "/work/github", "--field", "user" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "tony");

    f.ClearOutput();
    CHECK(f.Run({ "clip", "--entry", "/work/plain" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "'/work/plain' has no sensitive field"));
    CHECK(Contains(f.Err(), "hint: name the field to copy: clip /work/plain FIELD"));
    CHECK(clipboard.state->text == "tony");

    // Outside a nested shell the entry must be named.
    CHECK(f.Run({ "clip" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "no text or entry specified"));
    CHECK(f.source->requests.size() == 3);
}

TEST_CASE("clip TEXT and --clear need no profile and no password")
{
    ClipboardFixture clipboard;
    ShellFixture f({}, {}, false, clipboard.Hooks());
    CHECK(f.Run({ "clip", "some text" }) == sdk::ExitCode::Ok);
    CHECK(clipboard.state->text == "some text");
    CHECK(Contains(f.Err(), "copied the text"));
    CHECK(f.Run({ "clip", "--clear" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(clipboard.state->text);
    CHECK(f.source->requests.empty());

    CHECK(f.Run({ "clip", "x", "--entry", "/work/github" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "clip", "x", "--clear" }) == sdk::ExitCode::Usage);
}

TEST_CASE("clip without a clipboard fails cleanly")
{
    ShellFixture f; // tests have no clipboard unless they bring one
    CHECK(f.Run({ "clip", "x" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "pash: clip: no clipboard is available"));
}

TEST_CASE("help groups commands under their headings, in a fixed order")
{
    ShellFixture f;
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    const std::string out = f.Out();
    const std::size_t navigation = out.find("\nNavigation:\n");
    const std::size_t secrets = out.find("\nSecrets:\n");
    const std::size_t profiles = out.find("\nProfiles:\n");
    const std::size_t shell = out.find("\nShell:\n");
    REQUIRE(navigation != std::string::npos);
    REQUIRE(secrets != std::string::npos);
    REQUIRE(profiles != std::string::npos);
    REQUIRE(shell != std::string::npos);
    CHECK(navigation < secrets);
    CHECK(secrets < profiles);
    CHECK(profiles < shell);
    CHECK(out.find("(cd)") > navigation);
    CHECK(out.find("(cd)") < secrets);
    CHECK(out.find("  clip\n") > secrets);
    CHECK(out.find("(set)") > shell);
    CHECK_FALSE(Contains(out, "Built-in:"));
}

TEST_CASE("cd changes the current group, cd - goes back, and pwd shows it")
{
    ShellFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1", [](core::Vault& v) {
        v.CreateEntry(P("/work/github"));
        v.CreateGroup(P("/home"));
    });
    const SessionImpl& session = f.shell.GetSession();

    CHECK(f.Repl("cd work") == sdk::ExitCode::Ok);
    CHECK(session.Cwd() == P("/work"));
    CHECK(f.Repl("cd ../home") == sdk::ExitCode::Ok);
    CHECK(session.Cwd() == P("/home"));
    CHECK(f.Repl("pwd") == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/home\n");

    f.ClearOutput();
    CHECK(f.Repl("cd -") == sdk::ExitCode::Ok);
    CHECK(session.Cwd() == P("/work"));
    CHECK(f.Out() == "/work\n"); // cd - says where it went
    CHECK(f.Repl("cd") == sdk::ExitCode::Ok);
    CHECK(session.Cwd() == core::VaultPath());

    // Only into groups that exist; the current group stays otherwise.
    CHECK(f.Repl("cd /work/github") == sdk::ExitCode::Error);
    CHECK(f.Repl("cd /nowhere") == sdk::ExitCode::Error);
    CHECK(session.Cwd() == core::VaultPath());
    CHECK(f.source->requests.size() == 1); // unlocked once, at the first cd

    // Meaningless one-shot.
    CHECK(f.Run({ "cd", "/work" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "pwd" }) == sdk::ExitCode::Usage);
}

TEST_CASE("set and unset manage shell variables")
{
    ShellFixture f;
    SessionImpl& session = f.shell.GetSession();
    CHECK(f.Repl("set e '/work/my entry'") == sdk::ExitCode::Ok);
    CHECK(f.Repl("set n ''") == sdk::ExitCode::Ok);
    CHECK(session.Variable("e") == "/work/my entry");

    CHECK(f.Repl("set") == sdk::ExitCode::Ok);
    CHECK(f.Out() == "e=/work/my\\ entry\nn=''\n"); // quoted, to be typed back as it is
    f.ClearOutput();
    CHECK(f.Repl("set e") == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/my entry\n");

    CHECK(f.Repl("set 1x v") == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "'1x' is not a variable name"));
    CHECK(f.Repl("set missing") == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "no variable $missing"));

    CHECK(f.Repl("unset e never-set") == sdk::ExitCode::Usage); // never-set is not a name
    CHECK(session.Variable("e"));                               // nothing was unset
    CHECK(f.Repl("unset e nope") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Variable("e"));
    CHECK(f.Run({ "set", "x", "1" }) == sdk::ExitCode::Usage); // one-shot: nothing would remember it
}

TEST_CASE("passwd is profile passwd under its usual name")
{
    ShellFixture f({ "password1", "new password" });
    f.home.CreateProfile("alice", "password1");
    CHECK(f.Run({ "passwd" }) == sdk::ExitCode::Ok);
    CHECK(f.Opens("alice", "new password"));
    CHECK(Contains(f.Err(), "changed the master password of 'alice'"));
    REQUIRE(f.source->requests.size() == 2);
    CHECK(f.source->requests[0].purpose == PasswordPurpose::Reauth);
    CHECK(f.source->requests[1].purpose == PasswordPurpose::NewPassword);

    f.ClearOutput();
    CHECK(f.Run({ "passwd", "--help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "--rehash"));
}

TEST_CASE("config lists, shows, sets and unsets the settings of .pash.conf")
{
    ShellFixture f;
    const std::filesystem::path file = f.home.dir / ".pash.conf";
    tests::WriteFile(file, "# mine\ncolor = never\n");

    CHECK(f.Run({ "config" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "color               never\n"));
    CHECK(Contains(f.Out(), "auto-lock           10      default\n"));
    CHECK(Contains(f.Out(), "password-command    (none)  default\n"));

    f.ClearOutput();
    CHECK(f.Run({ "config", "auto-lock" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "10\n");

    CHECK(f.Run({ "config", "auto-lock", "5" }) == sdk::ExitCode::Ok);
    CHECK(tests::ReadFile(file) == "# mine\ncolor = never\nauto-lock = 5\n");
    CHECK(f.shell.Settings().autoLock == std::chrono::minutes(5)); // applied at once
    CHECK(f.Run({ "config", "--unset", "color" }) == sdk::ExitCode::Ok);
    CHECK(tests::ReadFile(file) == "# mine\nauto-lock = 5\n");
    CHECK_FALSE(f.shell.Settings().color);

    f.ClearOutput();
    CHECK(f.Run({ "config", "--path" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == file.string() + "\n");
}

TEST_CASE("--config selects a separate file for startup, editing and live reload")
{
    tests::TempDir dir;
    const auto file = dir / "test settings.conf";
    tests::WriteFile(file, "auto-lock = 3\n");
    ShellFixture f({}, { "--config", file.string() });
    CHECK(f.shell.Settings().autoLock == std::chrono::minutes(3));
    CHECK(f.Repl("config --path") == sdk::ExitCode::Ok);
    CHECK(f.Out() == file.string() + "\n");
    CHECK(f.Repl("config auto-lock 7") == sdk::ExitCode::Ok);
    CHECK(f.shell.Settings().autoLock == std::chrono::minutes(7));
    CHECK(tests::ReadFile(file) == "auto-lock = 7\n");
    CHECK(f.Repl("config --unset auto-lock") == sdk::ExitCode::Ok);
    CHECK(f.shell.Settings().autoLock == std::chrono::minutes(10));
    CHECK(tests::ReadFile(file).empty());
    CHECK_FALSE(std::filesystem::exists(f.home.dir / ".pash.conf"));
}

TEST_CASE("config --home reports the active home after the saved default changes")
{
    ShellFixture f;
    CHECK(f.Repl("config default-home other") == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Repl("config --home") == sdk::ExitCode::Ok);
    CHECK(f.Out() == f.home.dir.Path().string() + "\n");
    for (const std::string option : { "color", "--unset", "--keys", "--path" })
    {
        CHECK(f.Run({ "config", "--home", option }) == sdk::ExitCode::Usage);
    }
}

TEST_CASE("config --keys lists the keys; its help does not")
{
    ShellFixture f;
    CHECK(f.Run({ "config", "--keys" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "auto-lock = 10\n    Minutes without input"));
    CHECK(Contains(f.Out(), "default-profile\n    Profile used")); // no default: just the key
    for (const ConfigKey& key : ConfigKeys())
    {
        CHECK(Contains(f.Out(), key.setting.key));
    }

    f.ClearOutput();
    CHECK(f.Run({ "config", "--help" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "--keys"));
    CHECK_FALSE(Contains(f.Out(), "clipboard-clear"));
    CHECK(f.Run({ "config", "--keys", "color" }) == sdk::ExitCode::Usage);
}

TEST_CASE("config refuses what .pash.conf would not take, and changes nothing then")
{
    ShellFixture f;
    const std::filesystem::path file = f.home.dir / ".pash.conf";
    tests::WriteFile(file, "auto-lock = 5\n");

    CHECK(f.Run({ "config", "auto-lock", "soon" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "pash: config: auto-lock must be a whole number from 0 to 10080"));
    CHECK(f.Run({ "config", "colour", "never" }) == sdk::ExitCode::Usage); // not a key
    CHECK(f.Run({ "config", "password-command", "a\nb" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "config", "--unset" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "config", "--unset", "color", "never" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "config", "--path", "color" }) == sdk::ExitCode::Usage);
    CHECK(tests::ReadFile(file) == "auto-lock = 5\n");
}

TEST_CASE("config reads, writes and removes plugin settings as they are, never checking them")
{
    ShellFixture f;
    const std::filesystem::path file = f.home.dir / ".pash.conf";
    tests::WriteFile(file, "x.y = 1\n");

    CHECK(f.Run({ "config", "x.y" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "1\n");
    CHECK(f.Run({ "config", "x.colour", "any text at all" }) == sdk::ExitCode::Ok);
    CHECK(tests::ReadFile(file) == "x.y = 1\nx.colour = any text at all\n");
    CHECK(f.shell.Settings().values.at("x.colour") == "any text at all"); // applied at once

    f.ClearOutput();
    CHECK(f.Run({ "config" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "x.colour            any text at all\n"));
    CHECK(Contains(f.Out(), "x.y                 1\n"));

    // Nothing declares x.z, and .pash.conf does not set it.
    f.ClearOutput();
    CHECK(f.Run({ "config", "x.z" }) == sdk::ExitCode::Error);
    CHECK(Contains(f.Err(), "'x.z' is not set"));

    // A new value needs a well-formed key; any key .pash.conf has can still be read and removed.
    CHECK(f.Run({ "config", "X.Y", "1" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "a plugin setting is written <plugin>.<name>, in lower case"));
    CHECK(f.Run({ "config", "x.y", "two\nlines" }) == sdk::ExitCode::Usage);
    tests::WriteFile(file, "Odd.Key = 2\nx.y = 1\n");
    CHECK(f.Run({ "config", "--unset", "Odd.Key" }) == sdk::ExitCode::Ok);
    CHECK(tests::ReadFile(file) == "x.y = 1\n");

    // Plugin settings are read when they are used, so a change needs no restart.
    f.ClearOutput();
    CHECK(f.Repl("config x.y 2") == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Err(), "takes effect"));
}

TEST_CASE("config creates .pash.conf privately")
{
    ShellFixture f;
    const std::filesystem::path file = f.home.dir / ".pash.conf";
    CHECK(f.Run({ "config", "clipboard-clear", "0" }) == sdk::ExitCode::Ok);
    CHECK(tests::ReadFile(file) == "clipboard-clear = 0\n");
    CHECK(f.shell.Settings().clipboardClear == std::chrono::seconds(0));
#ifdef PASH_PLATFORM_POSIX
    CHECK((std::filesystem::status(file).permissions() & std::filesystem::perms::all) ==
          (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
}

#ifdef PASH_PLATFORM_POSIX
TEST_CASE("config keeps a .pash.conf that is a symlink, and changes the file it points to")
{
    ShellFixture f;
    const std::filesystem::path real = f.home.dir / "dotfiles.conf";
    tests::WriteFile(real, "color = never\n");
    std::filesystem::create_symlink(real, f.home.dir / ".pash.conf");
    CHECK(f.Run({ "config", "color", "always" }) == sdk::ExitCode::Ok);
    CHECK(std::filesystem::is_symlink(f.home.dir / ".pash.conf"));
    CHECK(tests::ReadFile(real) == "color = always\n");
}
#endif

TEST_CASE("in the interactive shell, config says which settings wait for the next start")
{
    ShellFixture f;
    CHECK(f.Repl("config auto-lock 3") == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Err(), "takes effect"));
    CHECK(f.Repl("config default-profile alice") == sdk::ExitCode::Ok);
    CHECK(Contains(f.Err(), "'default-profile' takes effect when pash starts again"));
    f.ClearOutput();
    f.shell.GetSession().SetInteractive(false);
    CHECK(f.Run({ "config", "allow-user-plugins", "true" }) == sdk::ExitCode::Ok);
    CHECK(f.Err().empty()); // one-shot: everything takes effect next time anyway
}

TEST_CASE("update checks only on request, escapes release notes and needs no profile")
{
    int requests = 0;
    ShellHooks hooks;
    hooks.spawn = [&](const platform::SpawnSpec& spec) {
        ++requests;
        CHECK(spec.argv.back() == "https://api.github.com/repos/" PASH_GITHUB_REPOSITORY "/releases/latest");
        spec.output->Append(R"({"draft":false,"prerelease":false,"tag_name":"v999.0.1","assets":[],)"
                            R"("body":"## Changes\r\n* **New** lines\u001b[31m"})");
        return platform::SpawnResult{ 0 };
    };
    ShellFixture f({}, {}, false, hooks);
    CHECK(f.Run({ "update", "--help" }) == sdk::ExitCode::Ok);
    CHECK(requests == 0);
    f.ClearOutput();
    CHECK(f.Run({ "update", "--check" }) == sdk::ExitCode::Ok);
    CHECK(requests == 1);
    CHECK(Contains(f.Out(), "https://github.com/" PASH_GITHUB_REPOSITORY "/releases/tag/v999.0.1"));
    CHECK(Contains(f.Out(), "Release notes:\n\nChanges\n  • New lines^[[31m\n\n"));
    CHECK_FALSE(Contains(f.Out(), "\033"));
    f.ClearOutput();
    CHECK(f.Repl("update") == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "Changes\n  • New lines^[[31m"));
    CHECK(Contains(f.Out(), "outside the interactive shell"));
    CHECK(requests == 2);
}

TEST_CASE("update --force offers the latest GitHub release even when it is the same or older")
{
    for (const std::string version : { PASH_VERSION, "0.0.0" })
    {
        ShellHooks hooks;
        hooks.spawn = [&](const platform::SpawnSpec& spec) {
            spec.output->Append(R"({"draft":false,"prerelease":false,"tag_name":"v)" + version + R"(","assets":[]})");
            return platform::SpawnResult{ 0 };
        };
        ShellFixture f({}, {}, false, hooks);
        CHECK(f.Run({ "update", "--check" }) == sdk::ExitCode::Ok);
        CHECK(Contains(f.Out(), "is up to date"));
        f.ClearOutput();
        CHECK(f.Run({ "update", "--check", "--force" }) == sdk::ExitCode::Ok);
        CHECK(Contains(f.Out(), "pash " PASH_VERSION " -> " + version));
    }
}

TEST_CASE("update --local checks offline and requires --force for reinstalls and downgrades")
{
    ShellHooks hooks;
    hooks.spawn = [](const platform::SpawnSpec&) {
        FAIL_CHECK("local checks must not start a process");
        return platform::SpawnResult{ 1 };
    };
    ShellFixture f({}, {}, false, hooks);
    tests::TempDir dir;
    const auto check = [&](const std::string& version) {
        const std::string archive = "pash-" + version + "-" PASH_UPDATE_TARGET + update::kArchiveExtension;
        tests::WriteFile(dir / "pash-update.json",
                         R"({"version":")" + version + R"(","packages":{")" + archive + R"(":{}}})");
        tests::WriteFile(dir / archive, "unused");
        return f.Run({ "update", "--local", dir.Path().string(), "--check" });
    };
    CHECK(f.Run({ "update", "--local", dir.Path().string(), "--check" }) != sdk::ExitCode::Ok);
    CHECK(check(PASH_VERSION) != sdk::ExitCode::Ok);
    CHECK(f.Run({ "update", "--local", dir.Path().string(), "--force", "--check" }) == sdk::ExitCode::Ok);
    CHECK(Contains(f.Out(), "unsigned local update"));
    CHECK(check("999.0.0") == sdk::ExitCode::Ok);
    CHECK(check("0.0.0") != sdk::ExitCode::Ok);
    CHECK(f.Run({ "update", "--local", dir.Path().string(), "--force", "--check" }) == sdk::ExitCode::Ok);
}

TEST_CASE("configured home creation requires confirmation and config remains usable")
{
    TestHome user;
    const auto file = user.dir / ".pash.conf";
    const auto target = user.dir / "My Data" / "pash";
    tests::WriteFile(file, "default-home = ~/My Data/pash\n");
    const auto run = [&](FakeConsole& fake, std::vector<std::string> command) {
        Shell shell(fake.console, user.WithUserHome());
        std::vector<std::string> args = { "pash", "--no-plugins", "-v" };
        args.insert(args.end(), command.begin(), command.end());
        std::vector<char*> argv;
        for (auto& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        return static_cast<sdk::ExitCode>(shell.Run(static_cast<int>(args.size()), argv.data()));
    };

    SUBCASE("yes creates parents and subsequent startup needs no terminal")
    {
        FakeConsole fake;
        fake.Fake().Type("y\r");
        CHECK(run(fake, { "help" }) == sdk::ExitCode::Ok);
        CHECK(Contains(fake.err.str(), "does not exist"));
        CHECK(Contains(fake.err.str(), "(default-home)"));
        CHECK(std::filesystem::is_directory(target));
        FakeConsole again({ 80, 20 }, false, false);
        CHECK(run(again, { "help" }) == sdk::ExitCode::Ok);
        CHECK_FALSE(Contains(again.err.str(), "does not exist"));
    }
    SUBCASE("declining, pressing Enter or interrupting never creates the directory")
    {
        for (const std::string answer : { "n\r", "\r", "\x03" })
        {
            FakeConsole fake;
            fake.Fake().Type(answer);
            const auto expected = answer == "\x03" ? sdk::ExitCode::Interrupted : sdk::ExitCode::Error;
            CHECK(run(fake, { "help" }) == expected);
            CHECK_FALSE(std::filesystem::exists(target));
        }
    }
    SUBCASE("no terminal needs --yes")
    {
        FakeConsole fake({ 80, 20 }, false, false);
        CHECK(run(fake, { "help" }) == sdk::ExitCode::NeedsInteraction);
        CHECK_FALSE(std::filesystem::exists(target));
        CHECK(run(fake, { "--yes", "help" }) == sdk::ExitCode::Ok);
        CHECK(std::filesystem::is_directory(target));
    }
    SUBCASE("a file blocking the path is an error")
    {
        tests::WriteFile(user.dir / "My Data", "keep");
        FakeConsole fake({ 80, 20 }, false, false);
        CHECK(run(fake, { "--yes", "help" }) == sdk::ExitCode::Error);
        CHECK(tests::ReadFile(user.dir / "My Data") == "keep");
    }
    SUBCASE("config --home expands the path without prompting or creating it")
    {
        FakeConsole fake({ 80, 20 }, false, false);
        CHECK(run(fake, { "config", "--home" }) == sdk::ExitCode::Ok);
        CHECK(fake.out.str() == target.string() + "\n");
        CHECK_FALSE(std::filesystem::exists(target));
    }
    SUBCASE("config repairs the shared setting across data homes")
    {
        FakeConsole fake({ 80, 20 }, false, false);
        CHECK(run(fake, { "config", "default-home" }) == sdk::ExitCode::Ok);
        CHECK(Contains(fake.out.str(), "~/My Data/pash"));
        CHECK(run(fake, { "--home", target.string(), "config", "default-home", "other" }) == sdk::ExitCode::Ok);
        CHECK(tests::ReadFile(file) == "default-home = other\n");
        CHECK(run(fake, { "config", "--unset", "default-home" }) == sdk::ExitCode::Ok);
        CHECK(tests::ReadFile(file).empty());
        CHECK_FALSE(std::filesystem::exists(target));
    }
}
