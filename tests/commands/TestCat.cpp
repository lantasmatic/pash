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

TEST_CASE("cat with fields prints their values as they are, for scripts")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "cat", "/work/github", "user", "#3" }) == sdk::ExitCode::Ok);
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
