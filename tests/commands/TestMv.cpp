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

TEST_CASE("mv into a group that exists keeps the names")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "mv", "/work/github", "/work/gitlab", "/home" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(Has(vault, "/home/github"));
    CHECK(Has(vault, "/home/gitlab"));
    CHECK_FALSE(Has(vault, "/work/github"));
    CHECK(vault.GetEntry(core::VaultPath::Parse("/home/github")).FieldCount() == 3);
}

TEST_CASE("mv to a new path renames, or moves and renames at once")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "rename", "/work/github", "/work/gh" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "move", "/work/gitlab", "/home/gl" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "mv", "/work/old", "/archive" }) == sdk::ExitCode::Ok); // a group
    const core::Vault vault = f.OnDisk();
    CHECK(Has(vault, "/work/gh"));
    CHECK(Has(vault, "/home/gl"));
    CHECK(Has(vault, "/archive"));
    CHECK_FALSE(Has(vault, "/work/old"));

    // Relative to the current group, like everything else.
    f.shell.GetSession().SetCwd(core::VaultPath::Parse("/work"));
    CHECK(f.Repl({ "mv", "gh", "github" }) == sdk::ExitCode::Ok);
    CHECK(Has(f.OnDisk(), "/work/github"));
}

TEST_CASE("mv never replaces anything, and refuses what cannot be")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "mv", "/work/github", "/work/gitlab" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("'/work/gitlab' already exists") != std::string::npos);
    CHECK(f.Run({ "mv", "/work/github", "/home/mail", "/nowhere" }) == sdk::ExitCode::Usage); // several: need a group
    CHECK(f.Run({ "mv", "/work/github", "/nowhere/" }) == sdk::ExitCode::Error); // a trailing / means a group
    CHECK(f.Err().find("no group '/nowhere'") != std::string::npos);
    CHECK(f.Run({ "mv", "/work", "/work/old" }) == sdk::ExitCode::Error); // into itself
    CHECK(f.Run({ "mv", "/missing", "/home" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "mv", "/work/github", "/missing/x" }) == sdk::ExitCode::Error);

    // All or nothing: the second source clashes, so the first stays too.
    CHECK(f.Run({ "mv", "/work/gitlab", "/home/mail", "/" }) == sdk::ExitCode::Ok);
    f.home.EditElsewhere("alice", "password1",
                         [](core::Vault& v) { v.CreateEntry(core::VaultPath::Parse("/work/clash")); });
    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.CreateEntry(core::VaultPath::Parse("/clash")); });
    CHECK(f.Run({ "mv", "/work/github", "/work/clash", "/" }) == sdk::ExitCode::Error);
    CHECK(Has(f.OnDisk(), "/work/github"));
}

TEST_CASE("mv of the current group moves the shell up")
{
    CommandFixture f(FillVault);
    f.shell.GetSession().SetCwd(core::VaultPath::Parse("/work/old"));
    CHECK(f.Repl({ "mv", "/work", "/job" }) == sdk::ExitCode::Ok);
    CHECK(f.shell.GetSession().Cwd() == core::VaultPath());
    CHECK(f.Err().find("the current group is gone; now in /") != std::string::npos);
}
