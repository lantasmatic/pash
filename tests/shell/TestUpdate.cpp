#include "BuildConfig.h"
#include "update/Package.h"
#include "update/Release.h"

#include <pash/console/Secret.h>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using namespace pash::update;
namespace platform = pash::shell::platform;

TEST_CASE("stable releases compare numerically and reject malformed tags")
{
    CHECK(ParseVersion("1.10.0") > ParseVersion("1.9.99"));
    CHECK(ParseVersion("2.0.0") > ParseVersion("1.99.1"));
    for (const std::string_view bad :
         { "", "1.0", "1..2", "1.2.3-rc1", "0.1.2.3", "01.2.3", "-1.0.0", "999999999999.0.0" })
    {
        CHECK_THROWS(ParseVersion(bad));
    }
    CHECK_THROWS(ParseRelease("{"));
    CHECK_THROWS(ParseRelease(R"({"draft":false,"prerelease":true,"tag_name":"v2.0.0","assets":[]})"));
    CHECK_THROWS(ParseRelease(R"({"draft":true,"prerelease":false,"tag_name":"v2.0.0","assets":[]})"));
    const Release release = ParseRelease(
        R"({"draft":false,"prerelease":false,"tag_name":"v2.0.0","assets":[{"name":"package"}],"body":null})");
    CHECK(release.notes.empty());
    CHECK(release.assets.contains("package"));
}

TEST_CASE("update fails closed on network or signature errors")
{
    for (int code : { 6, 22, 28 })
    {
        CHECK_THROWS(Latest([&](const platform::SpawnSpec&) { return platform::SpawnResult{ code }; }));
    }
    int calls = 0;
    const Release release{ "2.0.0",
                           "",
                           { "pash-update.json", "pash-update.sig",
                             std::string("pash-2.0.0-" PASH_UPDATE_TARGET) + kArchiveExtension } };
    const auto spawn = [&](const platform::SpawnSpec& spec) {
        ++calls;
        spec.output->Append(std::string(64, 'x'));
        return platform::SpawnResult{ 0 };
    };
    CHECK_THROWS_WITH(Stage(release, {}, spawn, std::string(64, 'a')), "release signature verification failed");
    CHECK(calls == 2);
}

TEST_CASE("updater only manages package paths")
{
    for (const std::string_view name : { "../pash", "/pash", "vault/test", "pash.conf", "plugins/../evil.dll",
                                         "plugins/a\\b.dll", "plugins/.hidden.so", "plugins/test.so:stream" })
    {
        CHECK_FALSE(IsPackageFile(name));
    }
    CHECK(IsPackageFile("plugins/git.so"));
    CHECK(IsPackageFile(kExecutable));
    CHECK(IsPackageFile(kUpdater));
}
