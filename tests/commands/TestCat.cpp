#include "CommandTest.h"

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
