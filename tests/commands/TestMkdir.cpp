#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("mkdir creates groups; -p creates parents and accepts groups that exist")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "mkdir", "/bank", "/work/new" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/bank"))->IsGroup());
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/work/new"))->IsGroup());

    CHECK(f.Run({ "mkdir", "/a/b" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("add -p") != std::string::npos);
    CHECK(f.Run({ "mkdir", "/work" }) == sdk::ExitCode::Error); // exists
    CHECK(f.Run({ "mkdir", "-p", "/a/b", "/work", "/" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().Find(core::VaultPath::Parse("/a/b"))->IsGroup());
    CHECK(f.Run({ "mkdir", "-p", "/work/github" }) == sdk::ExitCode::Error); // an entry, not a group
}
