#include "Config.h"

#include "core/TempDir.h"

#include <doctest/doctest.h>

#include <chrono>
#include <fstream>
#include <string>
#include <vector>

using namespace pash::shell;

namespace
{

bool AnyContains(const std::vector<std::string>& lines, std::string_view text)
{
    for (const std::string& line : lines)
    {
        if (line.find(text) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("an empty pash.conf gives the defaults")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("", "pash.conf", warnings);
    CHECK(warnings.empty());
    CHECK_FALSE(config.defaultProfile);
    CHECK_FALSE(config.color);
    CHECK(config.autoLock == std::chrono::minutes(10));
    CHECK(config.clipboardClear == std::chrono::seconds(30));
    CHECK_FALSE(config.passwordCommand);
    CHECK_FALSE(config.unlockAtStart);
    CHECK_FALSE(config.allowUserPlugins);
    CHECK(config.disabledPlugins.empty());
}

TEST_CASE("pash.conf sets every known key")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("# settings\n"
                                      "\n"
                                      "default-profile = alice\n"
                                      "  color=never  \n"
                                      "auto-lock = 0\r\n"
                                      "clipboard-clear = 45\n"
                                      "password-command = secret-tool lookup pash #main\n"
                                      "unlock-at-start = on\n"
                                      "allow-user-plugins = yes\n"
                                      "disabled-plugins = git, archive,,\n",
                                      "pash.conf", warnings);
    CHECK(warnings.empty());
    CHECK(config.defaultProfile == "alice");
    CHECK(config.color == "never");
    CHECK(config.autoLock == std::chrono::minutes(0));
    CHECK(config.clipboardClear == std::chrono::seconds(45));
    // '#' is a comment only at the start of a line.
    CHECK(config.passwordCommand == "secret-tool lookup pash #main");
    CHECK(config.unlockAtStart);
    CHECK(config.allowUserPlugins);
    CHECK(config.disabledPlugins == std::vector<std::string>{ "git", "archive" });
}

TEST_CASE("mistakes in pash.conf are warnings with line numbers, never errors")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("colour = never\n"
                                      "color = sometimes\n"
                                      "auto-lock = -1\n"
                                      "auto-lock = ten\n"
                                      "clipboard-clear = 99999999\n"
                                      "allow-user-plugins = maybe\n"
                                      "unlock-at-start = sometimes\n"
                                      "default-profile = bad name\n"
                                      "just words\n",
                                      "pash.conf", warnings);
    CHECK(warnings.size() == 10);
    CHECK(AnyContains(warnings, "pash.conf:1: unknown key 'colour'"));
    CHECK(AnyContains(warnings, "pash.conf:2: color must be"));
    CHECK(AnyContains(warnings, "pash.conf:3: auto-lock must be"));
    CHECK(AnyContains(warnings, "pash.conf:4: 'auto-lock' is set again"));
    CHECK(AnyContains(warnings, "pash.conf:5: clipboard-clear must be"));
    CHECK(AnyContains(warnings, "pash.conf:6: allow-user-plugins must be"));
    CHECK(AnyContains(warnings, "pash.conf:7: unlock-at-start must be true or false"));
    CHECK(AnyContains(warnings, "pash.conf:8: 'bad name' is not a valid profile name"));
    CHECK(AnyContains(warnings, "pash.conf:9: expected 'key = value'"));
    // Bad values leave the defaults in place.
    CHECK_FALSE(config.color);
    CHECK(config.autoLock == std::chrono::minutes(10));
    CHECK_FALSE(config.allowUserPlugins);
    CHECK_FALSE(config.defaultProfile);
}

TEST_CASE("a repeated key keeps the last value")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("color = always\ncolor = never\n", "pash.conf", warnings);
    CHECK(config.color == "never");
    CHECK(warnings.size() == 1);
}

TEST_CASE("control characters in pash.conf are escaped in warnings")
{
    std::vector<std::string> warnings;
    (void)ParseConfig("bad\x1b[31mkey = 1\n", "pash.conf", warnings);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find('\x1b') == std::string::npos);
}

TEST_CASE("LoadConfig reads a file, and a missing file is not a problem")
{
    pash::tests::TempDir dir;
    std::vector<std::string> warnings;
    CHECK_FALSE(LoadConfig(dir / "pash.conf", warnings).color);
    CHECK(warnings.empty());

    std::ofstream(dir / "pash.conf") << "color = always\nnope = 1\n";
    const Config config = LoadConfig(dir / "pash.conf", warnings);
    CHECK(config.color == "always");
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0] == "pash.conf:2: unknown key 'nope'");
}
