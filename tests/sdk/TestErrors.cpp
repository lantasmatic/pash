#include <pash/core/Error.h>
#include <pash/sdk/Access.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash;

TEST_CASE("sdk::Error carries an exit code and a hint")
{
    const sdk::Error error(sdk::ExitCode::Busy, "the vault is busy", "try again later");

    CHECK(std::string(error.what()) == "the vault is busy");
    CHECK(error.Code() == sdk::ExitCode::Busy);
    CHECK(error.Hint() == "try again later");
}

TEST_CASE("AccessDenied names both access levels")
{
    const sdk::AccessDenied error(sdk::Access::Read, sdk::Access::Write);
    const std::string message = error.what();

    CHECK(message.find("'write'") != std::string::npos);
    CHECK(message.find("'read'") != std::string::npos);
    CHECK(error.Code() == sdk::ExitCode::Error);
    CHECK(error.Granted() == sdk::Access::Read);
    CHECK(error.Requested() == sdk::Access::Write);
}

TEST_CASE("errors thrown from the shared libraries are caught by their base type")
{
    // Both types live in shared libraries (pash-core, pash-sdk); this binary only sees their exported typeinfo.
    bool caughtCore = false;
    try
    {
        throw core::NotFound("no such entry");
    }
    catch (const core::Error& e)
    {
        caughtCore = std::string(e.what()) == "no such entry";
    }
    CHECK(caughtCore);

    bool caughtSdk = false;
    try
    {
        throw sdk::AccessDenied(sdk::Access::None, sdk::Access::Read);
    }
    catch (const sdk::Error& e)
    {
        caughtSdk = e.Code() == sdk::ExitCode::Error;
    }
    CHECK(caughtSdk);
}

TEST_CASE("access levels are ordered and named")
{
    CHECK(sdk::Access::None < sdk::Access::Profile);
    CHECK(sdk::Access::Profile < sdk::Access::Read);
    CHECK(sdk::Access::Read < sdk::Access::Write);

    CHECK(sdk::ToString(sdk::Access::None) == "none");
    CHECK(sdk::ToString(sdk::Access::Profile) == "profile");
    CHECK(sdk::ToString(sdk::Access::Read) == "read");
    CHECK(sdk::ToString(sdk::Access::Write) == "write");
}
