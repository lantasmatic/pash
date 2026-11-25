#include "Config.h"

#include "core/TempDir.h"

#include <doctest/doctest.h>

#include <chrono>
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

    pash::tests::WriteFile(dir / "pash.conf", "color = always\nnope = 1\n");
    const Config config = LoadConfig(dir / "pash.conf", warnings);
    CHECK(config.color == "always");
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0] == "pash.conf:2: unknown key 'nope'");
}

TEST_CASE("EditConfigText changes one key and keeps every other byte")
{
    const std::string text = "# my settings\n"
                             "\n"
                             "color = never   \n"
                             "weird line\n"
                             "auto-lock=5\n"
                             "  # indented comment\n";
    CHECK(EditConfigText(text, "auto-lock", "15") == "# my settings\n"
                                                     "\n"
                                                     "color = never   \n"
                                                     "weird line\n"
                                                     "auto-lock = 15\n"
                                                     "  # indented comment\n");
    // A new key goes at the end.
    CHECK(EditConfigText(text, "clipboard-clear", "45") == text + "clipboard-clear = 45\n");
    // Removing a key drops its line, and nothing else.
    CHECK(EditConfigText(text, "color", std::nullopt) == "# my settings\n"
                                                         "\n"
                                                         "weird line\n"
                                                         "auto-lock=5\n"
                                                         "  # indented comment\n");
    CHECK(EditConfigText(text, "password-command", std::nullopt) == text); // not there: nothing to do
}

TEST_CASE("EditConfigText keeps the last of repeated keys, line endings, and a file without a final line break")
{
    CHECK(EditConfigText("color = always\nx = 1\ncolor = never\n", "color", "auto") == "x = 1\ncolor = auto\n");
    CHECK(EditConfigText("color = always\r\nauto-lock = 3\r\n", "auto-lock", "4") ==
          "color = always\r\nauto-lock = 4\r\n");
    CHECK(EditConfigText("color = always\r\n", "auto-lock", "4") == "color = always\r\nauto-lock = 4\r\n");
    CHECK(EditConfigText("color = always", "auto-lock", "4") == "color = always\nauto-lock = 4\n");
    CHECK(EditConfigText("auto-lock = 3", "auto-lock", "4") == "auto-lock = 4");
    CHECK(EditConfigText("", "color", "never") == "color = never\n");
    CHECK(EditConfigText("", "color", "  never ") == "color = never\n"); // trimmed, as ParseConfig reads it
    // '#' starts a comment only at the start of a line, so "#color = x" is not the key.
    CHECK(EditConfigText("#color = always\n", "color", "never") == "#color = always\ncolor = never\n");
}

TEST_CASE("a key with a dot belongs to a plugin, and is kept as written, unchecked")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("cat.results = maybe\n"
                                      "  git.remote.url =  https://example.com/x.git  \n"
                                      "Odd.Key=\n"
                                      "cat.results = yes\n",
                                      "pash.conf", warnings);
    // Only the repetition is a warning: what a plugin setting says is the plugin's business.
    REQUIRE(warnings.size() == 1);
    CHECK(AnyContains(warnings, "pash.conf:4: 'cat.results' is set again"));
    CHECK(config.pluginSettings.size() == 3);
    CHECK(config.pluginSettings.at("cat.results") == "yes");
    CHECK(config.pluginSettings.at("git.remote.url") == "https://example.com/x.git");
    CHECK(config.pluginSettings.at("Odd.Key").empty());

    CHECK(IsPluginKey("cat.results"));
    CHECK_FALSE(IsPluginKey("auto-lock"));
    CHECK(ConfigValue(config, "cat.results") == "yes");
    CHECK(ConfigValue(config, "cat.nope").empty());
    CHECK(CheckConfigValue("cat.results", "anything at all").empty());
    CHECK(CheckConfigValue("cat.results", "two\nlines") == "a value is one line, without control characters");
}

TEST_CASE("CheckConfigValue takes a value exactly as ParseConfig would")
{
    CHECK(CheckConfigValue("auto-lock", "0").empty());
    CHECK(CheckConfigValue("auto-lock", " 7 ").empty());
    CHECK(CheckConfigValue("auto-lock", "-1").find("auto-lock must be") == 0);
    CHECK(CheckConfigValue("color", "sometimes") == "color must be auto, always or never");
    CHECK(CheckConfigValue("default-profile", "bad name").find("not a valid profile name") != std::string::npos);
    CHECK(CheckConfigValue("default-profile", "").empty()); // empty: none
    CHECK(CheckConfigValue("unlock-at-start", "yes").empty());
    CHECK(CheckConfigValue("password-command", "secret-tool lookup pash alice").empty());
    CHECK(CheckConfigValue("password-command", "a\nb") == "a value is one line, without control characters");
    CHECK(CheckConfigValue("color", "never\x1b[31m").find("one line") != std::string::npos);
    CHECK(CheckConfigValue("nope", "1") == "unknown key 'nope'");
}

TEST_CASE("every key is described, and its value shown as pash.conf would hold it")
{
    for (const ConfigKey& key : ConfigKeys())
    {
        CHECK(FindConfigKey(key.name) == &key);
        CHECK_FALSE(key.help.empty());
        // The default shown is what an empty pash.conf gives.
        CHECK(ConfigValue(Config{}, key.name) == key.defaultValue);
        // And it is a value pash.conf accepts, unless it means "none".
        if (!key.defaultValue.empty())
        {
            CHECK(CheckConfigValue(key.name, key.defaultValue).empty());
        }
    }
    CHECK_FALSE(FindConfigKey("colour"));

    std::vector<std::string> warnings;
    const Config config = ParseConfig("auto-lock = 3\ndisabled-plugins = a, b\nunlock-at-start = on\n", "x", warnings);
    CHECK(ConfigValue(config, "auto-lock") == "3");
    CHECK(ConfigValue(config, "disabled-plugins") == "a, b");
    CHECK(ConfigValue(config, "unlock-at-start") == "true");
    CHECK(KeysInConfig("# c\nauto-lock = 3\nnope=1\njunk\n") == std::vector<std::string>{ "auto-lock", "nope" });
}

TEST_CASE("ReadConfigText: nothing for a missing file, the text otherwise")
{
    pash::tests::TempDir dir;
    CHECK_FALSE(ReadConfigText(dir / "pash.conf"));
    pash::tests::WriteFile(dir / "pash.conf", "color = never\r\n");
    CHECK(ReadConfigText(dir / "pash.conf") == "color = never\r\n");
}
