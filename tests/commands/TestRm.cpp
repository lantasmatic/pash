#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

namespace
{

bool Has(const core::Vault& vault, std::string_view path)
{
    return vault.Find(core::VaultPath::Parse(path)) != nullptr;
}

} // namespace

TEST_CASE("rm asks first on a terminal, and needs --yes or -f without one")
{
    CommandFixture f(FillVault);
    f.Keys().Type("n");
    CHECK(f.Run({ "rm", "/work/github" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("cancelled") != std::string::npos);
    CHECK(Has(f.OnDisk(), "/work/github"));
    f.Keys().Type("y");
    CHECK(f.Run({ "remove", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Has(f.OnDisk(), "/work/github"));

    CommandFixture script(FillVault, { .terminal = false, .outIsTerminal = false, .columns = 80, .globalOptions = {} });
    CHECK(script.Run({ "rm", "/work/gitlab" }) == sdk::ExitCode::NeedsInteraction);
    CHECK(script.source->requests.empty()); // asked before the password
    CHECK(script.Run({ "rm", "-f", "/work/gitlab" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Has(script.OnDisk(), "/work/gitlab"));

    CommandFixture yes(FillVault,
                       { .terminal = false, .outIsTerminal = false, .columns = 80, .globalOptions = { "-y" } });
    CHECK(yes.Run({ "rm", "/home/mail" }) == sdk::ExitCode::Ok);
}

TEST_CASE("rm removes groups only with -r, and never the root")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "rm", "-f", "/work/old" }) == sdk::ExitCode::Error); // even an empty one
    CHECK(f.Err().find("hint: add -r") != std::string::npos);
    CHECK(f.Run({ "rm", "-rf", "/" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("the root group cannot be removed") != std::string::npos);
    CHECK(f.Run({ "rm", "-rf", "/work" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Has(f.OnDisk(), "/work"));
    CHECK(Has(f.OnDisk(), "/home/mail"));
}

TEST_CASE("rm checks every path first; -f skips the missing ones")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "rm", "-y", "/work/github", "/missing" }) == sdk::ExitCode::Usage); // -y is pash's, not rm's
    CHECK(f.Run({ "rm", "-f", "/work/github", "/missing", "/work/old" }) == sdk::ExitCode::Error); // a group
    CHECK(Has(f.OnDisk(), "/work/github")); // nothing was removed
    CHECK(f.Run({ "rm", "-f", "/work/github", "/missing" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Has(f.OnDisk(), "/work/github"));

    // A path inside another one, or given twice, is fine.
    CHECK(f.Run({ "rm", "-rf", "/work/gitlab", "/work", "/work" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Has(f.OnDisk(), "/work"));
}

TEST_CASE("rm of the current group moves the shell up; its results are gone")
{
    CommandFixture f(FillVault, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    SessionImpl& session = f.shell.GetSession();
    CHECK(f.Repl({ "ls", "/work" }) == sdk::ExitCode::Ok);
    session.SetCwd(core::VaultPath::Parse("/work/old"));
    CHECK(f.Repl({ "rm", "-rf", "/work/old", "/work/github" }) == sdk::ExitCode::Ok);
    CHECK(session.Cwd() == core::VaultPath::Parse("/work"));
    CHECK(f.Err().find("the current group is gone; now in /work") != std::string::npos);
    CHECK(session.ResultGone(0));               // /work/old
    CHECK(session.ResultGone(1));               // /work/github
    CHECK(session.Result(2) == "/work/gitlab"); // the others keep their numbers
}
