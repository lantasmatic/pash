#include "CommandTest.h"

#include <filesystem>
#include <fstream>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("cat shows an entry with its sensitive values masked")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n"
                     "  user      tony\n"
                     "  password  ******\n"
                     "  notes     line one\n"
                     "            line two\n");
    f.ClearOutput();
    CHECK(f.Run({ "cat", "--show", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("  password  hunter2\n") != std::string::npos);

    CommandFixture empty([](core::Vault& v) { v.CreateEntry(core::VaultPath::Parse("/blank")); });
    CHECK(empty.Run({ "cat", "/blank" }) == sdk::ExitCode::Ok);
    CHECK(empty.Out() == "/blank\n  (no fields)\n");
}

TEST_CASE("on a terminal, cat shows each field's position")
{
    CommandFixture f(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(f.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n"
                     "  0  user      tony\n"
                     "  1  password  ******\n"
                     "  2  notes     line one\n"
                     "               line two\n");

    // The position addresses the field.
    f.ClearOutput();
    CHECK(f.Run({ "cat", "/work/github", "2", "0" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "line one\nline two\ntony\n");
    CHECK(f.Run({ "cat", "/work/github", "3" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("no field '3' in '/work/github'") != std::string::npos);

    // Ten fields or more: the column is as wide as the widest position.
    CommandFixture many(
        [](core::Vault& v) {
            v.CreateEntry(core::VaultPath::Parse("/e"));
            for (int i = 0; i < 11; ++i)
            {
                v.SetField(core::VaultPath::Parse("/e"), "f" + std::to_string(i), "v");
            }
        },
        { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(many.Run({ "cat", "/e" }) == sdk::ExitCode::Ok);
    CHECK(many.Out().find("\n   0  f0   v\n") != std::string::npos);
    CHECK(many.Out().find("\n  10  f10  v\n") != std::string::npos);
}

TEST_CASE("cat shows the note below the fields, never masked; --note prints it alone")
{
    const auto fill = [](core::Vault& v) {
        FillVault(v);
        v.SetNote(core::VaultPath::Parse("/work/github"), "Recovery codes are in\nthe safe.\n\nAsk Bob.");
        v.CreateEntry(core::VaultPath::Parse("/only"));
        v.SetNote(core::VaultPath::Parse("/only"), "just this");
    };
    CommandFixture f(fill);
    CHECK(f.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n"
                     "  user      tony\n"
                     "  password  ******\n"
                     "  notes     line one\n"
                     "            line two\n"
                     "\n"
                     "  Recovery codes are in\n"
                     "  the safe.\n"
                     "\n" // no trailing spaces on an empty line
                     "  Ask Bob.\n");
    f.ClearOutput();
    CHECK(f.Run({ "cat", "/only" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/only\n  (no fields)\n\n  just this\n");

    f.ClearOutput();
    CHECK(f.Run({ "cat", "--note", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "Recovery codes are in\nthe safe.\n\nAsk Bob.\n");
    f.ClearOutput();
    CHECK(f.Run({ "cat", "-n", "/work/gitlab" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().empty()); // no note, nothing printed
    CHECK(f.Run({ "cat", "-n", "/work/github", "user" }) == sdk::ExitCode::Usage);

    CommandFixture terminal(fill, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(terminal.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(terminal.Out().find("  2  notes     line one\n"
                              "               line two\n"
                              "\n"
                              "  Recovery codes are in\n") != std::string::npos);
}

TEST_CASE("cat with fields prints their values as they are, for scripts")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "cat", "/work/github", "user", "2" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "tony\nline one\nline two\n");

    // A sensitive value needs --show: a mask would be useless to a script. Nothing is printed then.
    f.ClearOutput();
    CHECK(f.Run({ "cat", "/work/github", "user", "password" }) == sdk::ExitCode::Error);
    CHECK(f.Out().empty());
    CHECK(f.Err().find("'password' is sensitive") != std::string::npos);
    f.ClearOutput();
    CHECK(f.Run({ "cat", "-s", "/work/github", "password" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "hunter2\n");

    CHECK(f.Run({ "cat", "/work/github", "nope" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "cat", "/work" }) == sdk::ExitCode::Error); // a group
    CHECK(f.Run({ "cat" }) == sdk::ExitCode::Usage);          // no entry, no scope
}

TEST_CASE("cat escapes control characters on a terminal only")
{
    const auto fill = [](core::Vault& v) {
        v.CreateEntry(core::VaultPath::Parse("/e"));
        // The vault refuses most control characters, but a carriage return could still overwrite a line.
        v.SetField(core::VaultPath::Parse("/e"), "title", "fake\rtitle", false);
    };
    CommandFixture piped(fill);
    CHECK(piped.Run({ "cat", "/e", "title" }) == sdk::ExitCode::Ok);
    CHECK(piped.Out() == "fake\rtitle\n");

    CommandFixture terminal(fill, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(terminal.Run({ "cat", "/e", "title" }) == sdk::ExitCode::Ok);
    CHECK(terminal.Out() == "fake^Mtitle\n");
    terminal.ClearOutput();
    CHECK(terminal.Run({ "cat", "/e" }) == sdk::ExitCode::Ok);
    CHECK(terminal.Out().find('\r') == std::string::npos);
}

TEST_CASE("cat in a nested shell takes the entry from its scope")
{
    CommandFixture f(FillVault);
    CHECK(f.Nested(core::VaultPath::Parse("/work/github"), { "cat", "user" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "tony\n");
    f.ClearOutput();
    CHECK(f.Nested(core::VaultPath::Parse("/work/github"), { "cat" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().starts_with("/work/github\n"));
}

TEST_CASE("with cat.results, cat in the interactive shell keeps the first nine fields as $0 to $8")
{
    CommandFixture f(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    SessionImpl& session = f.shell.GetSession();

    // Off by default.
    CHECK(f.Repl("cat /work/github") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.ResultValue(0));
    CHECK(f.Out().find("  0  user") != std::string::npos);

    CHECK(f.Run({ "config", "cat.results", "true" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Repl("cat /work/github") == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n"
                     "  $0  user      tony\n"
                     "  $1  password  ******\n"
                     "  $2  notes     line one\n"
                     "                line two\n");
    REQUIRE(session.ResultValue(1));
    CHECK(session.ResultValue(0)->View() == "tony");
    CHECK(session.ResultValue(1)->View() == "hunter2"); // sensitive ones too, though shown masked
    CHECK(session.ResultValue(2)->View() == "line one\nline two");

    // A shorter entry replaces only the first slots, as every list does.
    CHECK(f.Repl("cat /work/gitlab") == sdk::ExitCode::Ok);
    CHECK(session.ResultValue(0)->View() == "tony");
    REQUIRE(session.ResultValue(1));
    CHECK(session.ResultValue(1)->View() == "hunter2");

    // `clip $1` copies the first result without it ever being on the command line.
    CHECK(f.Repl("clip $1") == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == "hunter2");

    // Only the whole entry, and only in the interactive shell.
    session.ClearResults();
    CHECK(f.Repl("cat /work/github user") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.ResultValue(0));
    CHECK(f.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(session.ResultValue(0));
}

TEST_CASE("cat keeps the raw note as $9 for clip, even when the entry has no fields")
{
    const std::string note = "-----BEGIN PRIVATE KEY-----\n  a$1\\b\t  \n\n-----END PRIVATE KEY-----\n";
    CommandFixture f(
        [&](core::Vault& v) {
            FillVault(v);
            const auto path = core::VaultPath::Parse("/key");
            v.CreateEntry(path);
            v.SetNote(path, note);
            v.SetNote(core::VaultPath::Parse("/work/github"), "--clear");
        },
        { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    SessionImpl& session = f.shell.GetSession();
    CHECK(f.Repl("cat /key") == sdk::ExitCode::Ok);
    CHECK(f.Repl("cat -n /key") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));
    REQUIRE(f.Run({ "config", "cat.results", "true" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "cat", "-n", "/key" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));

    f.ClearOutput();
    CHECK(f.Repl("cat /key") == sdk::ExitCode::Ok);
    CHECK(f.Out().find("\n  $9  -----BEGIN PRIVATE KEY-----\n        a") != std::string::npos);
    CHECK(session.Result(9) == note);
    CHECK(f.Repl("clip $9") == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == note);
    CHECK(f.Err().find("PRIVATE KEY") == std::string::npos);

    CHECK(f.Repl("cat /work/github user") == sdk::ExitCode::Ok);
    CHECK(session.Result(9) == note);
    CHECK(f.Repl("cat /work/github") == sdk::ExitCode::Ok);
    CHECK(f.Repl("clip $9") == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == "--clear");
    CHECK(f.Repl("clip --clear") == sdk::ExitCode::Ok);
    CHECK_FALSE(f.clipboard.state->text);

    f.ClearOutput();
    CHECK(f.Repl("cat -n /key") == sdk::ExitCode::Ok);
    CHECK(f.Out().find("-----BEGIN PRIVATE KEY-----") == 0);
    CHECK(session.Result(1) == "hunter2");
    CHECK(f.Repl("copy \"$9\"") == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == note);
    CHECK(f.Repl("cat -n /work/gitlab") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));
    CHECK(f.Repl("clip $9") == sdk::ExitCode::Usage);
    CHECK(session.Result(1) == "hunter2");

    CHECK(f.Repl("cat /key") == sdk::ExitCode::Ok);
    CHECK(f.Repl("flush") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));
    CHECK(f.Repl("cat /key") == sdk::ExitCode::Ok);
    CHECK(f.Repl("lock") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));
}

TEST_CASE("cat reserves $9 for the note even with ten fields")
{
    CommandFixture f(
        [](core::Vault& v) {
            const auto path = core::VaultPath::Parse("/many");
            v.CreateEntry(path);
            for (int i = 0; i < 10; ++i)
            {
                v.SetField(path, "f" + std::to_string(i), std::to_string(i));
            }
            v.SetNote(path, "first\n\nlast");
            v.CreateEntry(core::VaultPath::Parse("/empty"));
        },
        { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    REQUIRE(f.Run({ "config", "cat.results", "true" }) == sdk::ExitCode::Ok);
    CHECK(f.Repl("cat /many") == sdk::ExitCode::Ok);
    CHECK(f.Out().find("  $8  f8  8\n   9  f9  9\n\n  $9  first\n\n      last\n") != std::string::npos);
    SessionImpl& session = f.shell.GetSession();
    CHECK(session.Result(8) == "8");
    CHECK(session.Result(9) == "first\n\nlast");
    CHECK(f.Repl("cat /empty") == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(9));
    CHECK(session.Result(8) == "8");
}

TEST_CASE("config checks cat.results; one written by hand that is not a boolean warns, and keeps nothing")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "config", "cat.results", "sometimes" }) == sdk::ExitCode::Usage);
    CHECK(f.Err().find("pash: config: cat.results must be true or false") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(f.home.dir / ".pash.conf"));

    std::ofstream(f.home.dir / ".pash.conf") << "cat.results = sometimes\n";
    (void)f.shell.ReloadConfig();
    f.ClearOutput();
    CHECK(f.Repl("cat /work/github") == sdk::ExitCode::Ok);
    CHECK(f.Err().find(".pash.conf: cat.results = 'sometimes' is not true or false; false applies") !=
          std::string::npos);
    CHECK_FALSE(f.shell.GetSession().ResultValue(0));
    // A one-shot cat never reads it.
    f.ClearOutput();
    CHECK(f.Run({ "cat", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(f.Err().empty());
}

TEST_CASE("cat documents its setting, and config knows it")
{
    CommandFixture f;
    CHECK(f.Run({ "cat", "--help" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("SETTINGS (.pash.conf; change them with 'config'):\n"
                       "  cat.results [false]             true or false.") != std::string::npos);
    f.ClearOutput();
    CHECK(f.Run({ "help", "cat" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("  cat.results [false]") != std::string::npos);

    f.ClearOutput();
    CHECK(f.Run({ "config", "--keys" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("cat.results = false\n    true or false.") != std::string::npos);
    f.ClearOutput();
    CHECK(f.Run({ "config", "cat.results" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "false\n"); // the declared default
    f.ClearOutput();
    CHECK(f.Run({ "config" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("cat.results         false   default\n") != std::string::npos);
}

TEST_CASE("cat colors visible links and keeps results and redirected selections raw")
{
    const std::string url = "https://example.org";
    const std::string note = "See\n" + url + ".";
    const auto fill = [&](core::Vault& v) {
        const auto path = core::VaultPath::Parse("/site");
        v.CreateEntry(path);
        v.SetField(path, "other", url);
        v.SetField(path, "password", "https://hidden.example");
        v.SetNote(path, note);
    };
    CommandFixture f(fill, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    REQUIRE(f.Run({ "config", "cat.results", "true" }) == sdk::ExitCode::Ok);
    constexpr auto depth = console::ColorDepth::Basic;
    f.fake.console.SetColors(depth, depth, depth);
    const auto link = console::Paint(url, console::styles::Link, depth);
    REQUIRE(f.Repl("cat /site") == sdk::ExitCode::Ok);
    CHECK(f.Out().find(link + "\n") != std::string::npos);
    CHECK(f.Out().find(link + ".\n") != std::string::npos);
    CHECK(f.Out().find("hidden.example") == std::string::npos);
    CHECK(f.shell.GetSession().Result(0) == url);
    REQUIRE(f.Repl("clip $9") == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == note);
    f.ClearOutput();
    REQUIRE(f.Run({ "cat", "/site", "other" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == link + "\n");
    f.ClearOutput();
    REQUIRE(f.Run({ "cat", "-n", "/site" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "See\n" + link + ".\n");

    CommandFixture pipe(fill);
    pipe.fake.console.SetColors(depth, depth, depth);
    REQUIRE(pipe.Run({ "cat", "/site", "other" }) == sdk::ExitCode::Ok);
    REQUIRE(pipe.Run({ "cat", "-n", "/site" }) == sdk::ExitCode::Ok);
    CHECK(pipe.Out() == url + "\n" + note + "\n");
}
