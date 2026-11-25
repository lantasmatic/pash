#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("ls lists a group one per line for a pipe, groups first")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "ls" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "home/\nwork/\n");
    f.ClearOutput();
    CHECK(f.Run({ "l", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "old/\ngithub\ngitlab\nmy entry\n");
    f.ClearOutput();
    CHECK(f.Run({ "ls", "/work/github" }) == sdk::ExitCode::Ok); // an entry lists itself
    CHECK(f.Out() == "github\n");
    f.ClearOutput();
    CHECK(f.Run({ "ls", "/work/old" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().empty());
    CHECK(f.Run({ "ls", "/nowhere" }) == sdk::ExitCode::Error);
}

TEST_CASE("ls on a terminal uses columns, and numbers them in the interactive shell")
{
    // 30 columns would hold all four on one line.
    CommandFixture f(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 25, .globalOptions = {} });
    CHECK(f.Run({ "ls", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "old/    gitlab\ngithub  my entry\n");

    f.ClearOutput();
    CHECK(f.Repl({ "ls", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "$0 old/    $2 gitlab\n$1 github  $3 my entry\n");
    const SessionImpl& session = f.shell.GetSession();
    CHECK(session.Result(0) == "/work/old");
    CHECK(session.Result(3) == "/work/my entry");

    f.ClearOutput();
    CHECK(f.Repl({ "ls", "-1", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "$0 old/\n$1 github\n$2 gitlab\n$3 my entry\n");
}

TEST_CASE("ls lists the current group in the interactive shell")
{
    CommandFixture f(FillVault);
    f.shell.GetSession().SetCwd(core::VaultPath::Parse("/home"));
    CHECK(f.Repl({ "ls" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "mail\n");
    CHECK(f.shell.GetSession().Result(0) == "/home/mail");
}

TEST_CASE("ls -l shows each one's kind and size")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "ls", "-l", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "group  0 items   old/\n"
                     "entry  3 fields  github\n"
                     "entry  1 field   gitlab\n"
                     "entry  1 field   my entry\n");

    CommandFixture terminal(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(terminal.Repl({ "ls", "--long", "/" }) == sdk::ExitCode::Ok);
    CHECK(terminal.Out() == "$0  group  1 item   home/\n"
                            "$1  group  4 items  work/\n");
    CHECK(terminal.shell.GetSession().Result(1) == "/work");
}

TEST_CASE("ls numbers only the first ten, $0 to $9")
{
    CommandFixture f(
        [](core::Vault& v) {
            for (int i = 0; i < 12; ++i)
            {
                v.CreateEntry(core::VaultPath::Parse("/e" + std::string(i < 10 ? "0" : "") + std::to_string(i)));
            }
        },
        { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(f.Repl({ "ls", "-1" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().starts_with("$0 e00\n$1 e01\n"));
    CHECK(f.Out().find("$9 e09\n   e10\n   e11\n") != std::string::npos);
    CHECK(f.shell.GetSession().Result(9) == "/e09");
    CHECK_FALSE(f.shell.GetSession().Result(10));
}
