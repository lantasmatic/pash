#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("find looks for names in any case, under a group")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "find", "GIT" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n/work/gitlab\n");
    f.ClearOutput();
    CHECK(f.Run({ "f", "o" }) == sdk::ExitCode::Ok); // groups too, and never the starting group itself
    CHECK(f.Out() == "/home/\n/work/\n/work/old/\n");
    f.ClearOutput();
    CHECK(f.Run({ "find", "/home", "a" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/home/mail\n");
}

TEST_CASE("find -a also looks in field names and in values that are not sensitive")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "find", "-a", "TONY" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n/work/gitlab\n");
    f.ClearOutput();
    CHECK(f.Run({ "find", "-a", "url" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/my entry\n");
    // A password is never matched: find must not confirm guesses.
    CHECK(f.Run({ "find", "-a", "hunter2" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "find", "-a", "1234" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "find", "tony" }) == sdk::ExitCode::Error); // without -a, names only
}

TEST_CASE("find -a also looks in notes")
{
    CommandFixture f([](core::Vault& v) {
        FillVault(v);
        v.SetNote(core::VaultPath::Parse("/work/gitlab"), "Recovery codes\nare in the SAFE");
    });
    CHECK(f.Run({ "find", "-a", "safe" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/gitlab\n");
    CHECK(f.Run({ "find", "safe" }) == sdk::ExitCode::Error);
}

TEST_CASE("find -r takes a regular expression")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "find", "-r", "^git(hub|LAB)$" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/github\n/work/gitlab\n");
    CHECK(f.Run({ "find", "-r", "(" }) == sdk::ExitCode::Usage);
    CHECK(f.Err().find("is not a regular expression") != std::string::npos);
}

TEST_CASE("find numbers its results in the interactive shell, and keeps the old ones when nothing matches")
{
    CommandFixture f(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(f.Repl({ "find", "git" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "$0 /work/github\n$1 /work/gitlab\n"); // always one per line: paths are long
    CHECK(f.shell.GetSession().Result(1) == "/work/gitlab");

    // Nothing found changes no result.
    CHECK(f.Repl({ "find", "nothing-like-it" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("pash: find: nothing matches 'nothing-like-it'") != std::string::npos);
    CHECK(f.shell.GetSession().Result(0) == "/work/github");
}
