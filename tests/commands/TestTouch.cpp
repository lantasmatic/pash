#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("touch creates entries; one that exists stays as it is")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "touch", "/work/new", "/work/github", "/home/other" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.Find(core::VaultPath::Parse("/work/new"))->IsEntry());
    CHECK(vault.Find(core::VaultPath::Parse("/home/other"))->IsEntry());
    CHECK(vault.GetEntry(core::VaultPath::Parse("/work/github")).FieldCount() == 3); // untouched
}

TEST_CASE("touch needs -p for missing groups, refuses a group, and changes nothing then")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "touch", "/a/b/c" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("hint: add -p to create the groups above it") != std::string::npos);
    CHECK(f.Run({ "touch", "/x", "/work" }) == sdk::ExitCode::Error); // /work is a group: /x is not created either
    CHECK(f.Err().find("'/work' is a group") != std::string::npos);
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/x")) == nullptr);

    CHECK(f.Run({ "touch", "-p", "/a/b/c" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/a/b"))->IsGroup());
}

TEST_CASE("touch is relative to the current group")
{
    CommandFixture f(FillVault);
    f.shell.GetSession().SetCwd(core::VaultPath::Parse("/work"));
    CHECK(f.Repl({ "touch", "fresh" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/work/fresh")) != nullptr);
}
