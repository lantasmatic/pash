#include "FakeContext.h"

#include <pash/sdk/Settings.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash;

TEST_CASE("ParseBool takes the booleans pash.conf takes")
{
    for (const char* yes : { "true", "yes", "on", "1" })
    {
        CHECK(sdk::ParseBool(yes) == true);
    }
    for (const char* no : { "false", "no", "off", "0" })
    {
        CHECK(sdk::ParseBool(no) == false);
    }
    CHECK_FALSE(sdk::ParseBool("True"));
    CHECK_FALSE(sdk::ParseBool(""));
    CHECK_FALSE(sdk::ParseBool("maybe"));
}

TEST_CASE("BoolSetting gives the fallback when the setting is missing or not a boolean, and warns for the latter")
{
    sdk::test::FakeContext ctx;
    CHECK(sdk::BoolSetting(ctx, "cat.results", true));
    CHECK_FALSE(sdk::BoolSetting(ctx, "cat.results", false));
    CHECK(ctx.Errors().empty());

    ctx.settings["cat.results"] = "yes";
    CHECK(sdk::BoolSetting(ctx, "cat.results", false));
    ctx.settings["cat.results"] = "off";
    CHECK_FALSE(sdk::BoolSetting(ctx, "cat.results", true));

    ctx.settings["cat.results"] = "maybe\x1b[31m";
    CHECK_FALSE(sdk::BoolSetting(ctx, "cat.results", false));
    CHECK(ctx.Errors() ==
          "pash: warning: pash.conf: cat.results = 'maybe^[[31m' is not true or false; false applies\n");
}
