#include "FakeContext.h"

#include <pash/core/Error.h>
#include <pash/core/VaultPath.h>
#include <pash/sdk/Arg.h>
#include <pash/sdk/ArgSpec.h>
#include <pash/sdk/Arguments.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash;
using sdk::test::FakeContext;

namespace
{

sdk::ArgSpec SetSpec()
{
    sdk::ArgSpec spec;
    spec.Positional("entry", "Entry").Kind(sdk::ValueKind::Entry);
    spec.Positional("field", "Field").Kind(sdk::ValueKind::Field).Required();
    return spec;
}

} // namespace

TEST_CASE("EntryOrScope resolves a given entry against the current group")
{
    const sdk::ArgSpec spec = SetSpec();
    sdk::Arguments args(spec);
    args.AddValue("entry", "github");
    args.AddValue("field", "password");

    FakeContext ctx;
    ctx.session.cwd = core::VaultPath::Parse("/work");
    CHECK(sdk::arg::EntryOrScope(ctx, args, "entry").ToString() == "/work/github");

    // A given entry wins over the scope.
    ctx.session.scope = core::VaultPath::Parse("/home/mail");
    CHECK(sdk::arg::EntryOrScope(ctx, args, "entry").ToString() == "/work/github");
}

TEST_CASE("EntryOrScope falls back to the nested scope")
{
    const sdk::ArgSpec spec = SetSpec();
    sdk::Arguments args(spec);
    args.AddValue("field", "password");

    FakeContext ctx;
    ctx.session.scope = core::VaultPath::Parse("/work/github");
    CHECK(sdk::arg::EntryOrScope(ctx, args, "entry").ToString() == "/work/github");
}

TEST_CASE("EntryOrScope without an entry or a scope is a usage error")
{
    const sdk::ArgSpec spec = SetSpec();
    sdk::Arguments args(spec);
    args.AddValue("field", "password");

    FakeContext ctx;
    try
    {
        (void)sdk::arg::EntryOrScope(ctx, args, "entry");
        FAIL("expected a usage error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(e.Code() == sdk::ExitCode::Usage);
        CHECK(std::string(e.what()) == "missing ENTRY");
        CHECK_FALSE(e.Hint().empty());
    }
}

TEST_CASE("EntryOrScope rejects an invalid path")
{
    const sdk::ArgSpec spec = SetSpec();
    sdk::Arguments args(spec);
    args.AddValue("entry", std::string("bad\x01name"));
    args.AddValue("field", "password");

    FakeContext ctx;
    CHECK_THROWS_AS((void)sdk::arg::EntryOrScope(ctx, args, "entry"), core::InvalidName);
}

TEST_CASE("the fake context enforces access levels like the shell")
{
    FakeContext none;
    CHECK_THROWS_AS((void)none.GetProfile(), sdk::AccessDenied);
    CHECK_THROWS_AS((void)none.GetVault(), sdk::AccessDenied);

    FakeContext reader(sdk::Access::Read);
    CHECK_NOTHROW((void)reader.GetProfile());
    CHECK_NOTHROW((void)reader.GetVault());
    CHECK_THROWS_AS((void)reader.EditVault(), sdk::AccessDenied);
}
