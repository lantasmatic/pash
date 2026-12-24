#include "Paths.h"

#include "core/TempDir.h"

#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>

using namespace pash;
using namespace pash::shell;

namespace
{

platform::EnvironmentLookup Environment(std::map<std::string, std::string> variables)
{
    return [variables](const char* name) -> std::optional<std::string> {
        const auto it = variables.find(name);
        if (it == variables.end())
        {
            return std::nullopt;
        }
        return it->second;
    };
}

} // namespace

TEST_CASE("--home wins over everything")
{
    tests::TempDir dir;
    const DataHome home = ResolveHome(dir / "chosen", Environment({ { "PASH_HOME", (dir / "env").string() } }));
    CHECK(home.source == HomeSource::Option);
    CHECK(home.directory == dir / "chosen");
}

TEST_CASE("PASH_HOME overrides the OS default unless empty")
{
    tests::TempDir dir;
    const auto env = Environment({ { "PASH_HOME", (dir / "env").string() }, { "HOME", (dir / "user").string() } });
    CHECK(ResolveHome(std::nullopt, env).source == HomeSource::Environment);
    CHECK(ResolveHome(std::nullopt, env).directory == dir / "env");

    // An empty PASH_HOME counts as unset.
    const auto emptyHome = Environment({ { "PASH_HOME", "" }, { "HOME", (dir / "user").string() } });
    CHECK(ResolveHome(std::nullopt, emptyHome).source == HomeSource::Default);
}

TEST_CASE("the home is absolute and normalised")
{
    const auto env = Environment({});
    const DataHome home = ResolveHome(std::filesystem::path("relative/./x/../home/"), env, {});
    CHECK(home.directory.is_absolute());
    CHECK(home.directory.filename() == "home");
    CHECK(home.directory == std::filesystem::current_path() / "relative" / "home");
}

#ifdef PASH_PLATFORM_LINUX
TEST_CASE("the Linux default follows the XDG base directories")
{
    const DataHome xdg = ResolveHome(std::nullopt, Environment({ { "XDG_DATA_HOME", "/data" }, { "HOME", "/u" } }), {});
    CHECK(xdg.source == HomeSource::Default);
    CHECK(xdg.directory == "/data/pash");

    // A relative XDG_DATA_HOME is invalid and ignored.
    CHECK(ResolveHome(std::nullopt, Environment({ { "XDG_DATA_HOME", "rel" }, { "HOME", "/u" } }), {}).directory ==
          "/u/.local/share/pash");
    CHECK(ResolveHome(std::nullopt, Environment({ { "HOME", "/u" } }), {}).directory == "/u/.local/share/pash");
}
#endif

#ifdef PASH_PLATFORM_MACOS
TEST_CASE("the macOS default is in Application Support")
{
    CHECK(ResolveHome(std::nullopt, Environment({ { "HOME", "/Users/u" } }), {}).directory ==
          "/Users/u/Library/Application Support/pash");
}
#endif

TEST_CASE("the files under the home")
{
    const std::filesystem::path home = "/h";
    CHECK(VaultRoot(home) == std::filesystem::path("/h") / "vault");
    CHECK(UserPluginDir(home) == std::filesystem::path("/h") / "plugins");
}

TEST_CASE("the user configuration is independent of the data home")
{
    tests::TempDir dir;
    const auto env = Environment({ { "HOME", dir.Path().string() },
                                   { "USERPROFILE", dir.Path().string() },
                                   { "PASH_HOME", (dir / "data").string() } });
    const auto user = platform::UserHome(env);
    REQUIRE(user);
    CHECK(ResolveConfig({}, env, user) == dir / ".pash.conf");
    const auto local = dir / "local";
    CHECK(ExpandHome("~/My Data", local, user) == dir / "My Data");
    CHECK(ExpandHome("My Data", local, user) == local / "My Data");
    CHECK(ExpandHome("~", local, user) == *user);
    CHECK(ExpandHome(dir.Path().string(), local, {}) == dir.Path());
}

TEST_CASE("config paths prefer the option, then PASH_CONFIG, then the user file")
{
    tests::TempDir dir;
    const auto env = Environment({ { "PASH_CONFIG", "./local/test file.conf" } });
    const auto cwd = std::filesystem::current_path();
    CHECK(ResolveConfig("other.conf", env, dir.Path()) == cwd / "other.conf");
    CHECK(ResolveConfig({}, env, {}) == cwd / "local" / "test file.conf");
    CHECK(ResolveConfig({}, Environment({ { "PASH_CONFIG", "" } }), dir.Path()) == dir / ".pash.conf");
    CHECK(ResolveConfig({}, Environment({}), {}).empty());
}

TEST_CASE("default-home overrides only the OS fallback")
{
    tests::TempDir dir;
    const auto path = dir / "sub/../configured/";
    const auto env = Environment({ { "PASH_HOME", (dir / "data").string() } });
    const auto empty = Environment({});
    const auto configured = ResolveHome({}, empty, path);
    CHECK(configured.source == HomeSource::Config);
    CHECK(configured.directory == dir / "configured");
    CHECK(ResolveHome({}, env, path).source == HomeSource::Environment);
    CHECK(ResolveHome(dir / "chosen", env, path).source == HomeSource::Option);
}
