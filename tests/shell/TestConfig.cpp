#include "Config.h"

#include "core/TempDir.h"

#include <doctest/doctest.h>

#include <pash/sdk/Settings.h>

#include <chrono>
#include <stdexcept>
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

TEST_CASE("an empty .pash.conf gives the defaults")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("", ".pash.conf", warnings);
    CHECK(warnings.empty());
    CHECK_FALSE(config.defaultHome);
    CHECK_FALSE(config.defaultProfile);
    CHECK_FALSE(config.color);
    CHECK(config.autoLock == std::chrono::minutes(10));
    CHECK(config.clipboardClear == std::chrono::seconds(30));
    CHECK_FALSE(config.passwordCommand);
    CHECK_FALSE(config.unlockAtStart);
    CHECK(config.banner);
    CHECK_FALSE(config.allowUserPlugins);
    CHECK(config.disabledPlugins.empty());
}

TEST_CASE(".pash.conf sets every known key")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("# settings\n"
                                      "\n"
                                      "default-home = ~/My Data\n"
                                      "default-profile = alice\n"
                                      "  color=never  \n"
                                      "auto-lock = 0\r\n"
                                      "clipboard-clear = 45\n"
                                      "password-command = secret-tool lookup pash #main\n"
                                      "unlock-at-start = on\n"
                                      "banner = off\n"
                                      "allow-user-plugins = yes\n"
                                      "disabled-plugins = git, archive,,\n",
                                      ".pash.conf", warnings);
    CHECK(warnings.empty());
    CHECK(config.defaultHome == "~/My Data");
    CHECK(config.defaultProfile == "alice");
    CHECK(config.color == "never");
    CHECK(config.autoLock == std::chrono::minutes(0));
    CHECK(config.clipboardClear == std::chrono::seconds(45));
    // '#' is a comment only at the start of a line.
    CHECK(config.passwordCommand == "secret-tool lookup pash #main");
    CHECK(config.unlockAtStart);
    CHECK_FALSE(config.banner);
    CHECK(config.allowUserPlugins);
    CHECK(config.disabledPlugins == std::vector<std::string>{ "git", "archive" });
}

TEST_CASE("mistakes in .pash.conf are warnings with line numbers, never errors")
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
                                      ".pash.conf", warnings);
    CHECK(warnings.size() == 10);
    CHECK(AnyContains(warnings, ".pash.conf:1: unknown key 'colour'"));
    CHECK(AnyContains(warnings, ".pash.conf:2: color must be"));
    CHECK(AnyContains(warnings, ".pash.conf:3: auto-lock must be"));
    CHECK(AnyContains(warnings, ".pash.conf:4: 'auto-lock' is set again"));
    CHECK(AnyContains(warnings, ".pash.conf:5: clipboard-clear must be"));
    CHECK(AnyContains(warnings, ".pash.conf:6: allow-user-plugins must be"));
    CHECK(AnyContains(warnings, ".pash.conf:7: unlock-at-start must be true or false"));
    CHECK(AnyContains(warnings, ".pash.conf:8: default-profile must be a valid profile name"));
    CHECK(AnyContains(warnings, ".pash.conf:9: expected 'key = value'"));
    // Bad values leave the defaults in place.
    CHECK_FALSE(config.color);
    CHECK(config.autoLock == std::chrono::minutes(10));
    CHECK_FALSE(config.allowUserPlugins);
    CHECK_FALSE(config.defaultHome);
    CHECK_FALSE(config.defaultProfile);
}

TEST_CASE("a repeated key keeps the last value")
{
    std::vector<std::string> warnings;
    const Config config = ParseConfig("color = always\ncolor = never\n", ".pash.conf", warnings);
    CHECK(config.color == "never");
    CHECK(warnings.size() == 1);
}

TEST_CASE("control characters in .pash.conf are escaped in warnings")
{
    std::vector<std::string> warnings;
    (void)ParseConfig("bad\x1b[31mkey = 1\n", ".pash.conf", warnings);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find('\x1b') == std::string::npos);
}

TEST_CASE("LoadConfig reads a file, and a missing file is not a problem")
{
    pash::tests::TempDir dir;
    std::vector<std::string> warnings;
    CHECK_FALSE(LoadConfig(dir / ".pash.conf", warnings).color);
    CHECK(warnings.empty());

    pash::tests::WriteFile(dir / ".pash.conf", "color = always\nnope = 1\n");
    const Config config = LoadConfig(dir / ".pash.conf", warnings);
    CHECK(config.color == "always");
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0] == ".pash.conf:2: unknown key 'nope'");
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
                                      ".pash.conf", warnings);
    // Only the repetition is a warning: what a plugin setting says is the plugin's business.
    REQUIRE(warnings.size() == 1);
    CHECK(AnyContains(warnings, ".pash.conf:4: 'cat.results' is set again"));
    CHECK(config.values.size() == 3);
    CHECK(config.values.at("cat.results") == "yes");
    CHECK(config.values.at("git.remote.url") == "https://example.com/x.git");
    CHECK(config.values.at("Odd.Key").empty());

    CHECK(IsPluginKey("cat.results"));
    CHECK_FALSE(IsPluginKey("auto-lock"));
    CHECK_FALSE(FindConfigKey("cat.results")); // pash's own keys only
}

TEST_CASE("a plugin setting is checked as its command declares it, or takes any value")
{
    const ConfigKey declared{ .setting = { .key = "cat.results",
                                           .help = "Keep the values",
                                           .defaultValue = "false",
                                           .check = pash::sdk::check::Boolean() },
                              .live = true,
                              .store = {} };
    CHECK(CheckConfigValue(declared, "yes").empty());
    CHECK(CheckConfigValue(declared, "maybe") == "cat.results must be true or false");
    CHECK(CheckConfigValue(declared, "two\nlines") == "a value is one line, without control characters");
    CHECK(ConfigValue(Config{}, declared) == "false");

    const ConfigKey loose{ .setting = { .key = "x.y", .help = {}, .defaultValue = {}, .check = {} },
                           .live = true,
                           .store = {} };
    CHECK(CheckConfigValue(loose, "anything at all").empty());

    // A check that throws is a problem, not a crash.
    const ConfigKey broken{ .setting = { .key = "x.z",
                                         .help = {},
                                         .defaultValue = {},
                                         .check = [](std::string_view) -> std::string {
                                             throw std::runtime_error("bug in the plugin");
                                         } },
                            .live = true,
                            .store = {} };
    CHECK(CheckConfigValue(broken, "1") == "x.z could not be checked: bug in the plugin");
}

TEST_CASE("CheckConfigValue takes a value exactly as ParseConfig would")
{
    const auto check = [](std::string_view key, std::string_view value) {
        const ConfigKey* known = FindConfigKey(key);
        REQUIRE(known);
        return CheckConfigValue(*known, value);
    };
    CHECK(check("auto-lock", "0").empty());
    CHECK(check("auto-lock", " 7 ").empty());
    CHECK(check("auto-lock", "-1") == "auto-lock must be a whole number from 0 to 10080");
    CHECK(check("clipboard-clear", "86401") == "clipboard-clear must be a whole number from 0 to 86400");
    CHECK(check("color", "sometimes") == "color must be auto, always or never");
    CHECK(check("default-profile", "bad name") == "default-profile must be a valid profile name");
    CHECK(check("default-profile", "").empty()); // empty: none
    CHECK(check("unlock-at-start", "yes").empty());
    CHECK(check("unlock-at-start", "maybe") == "unlock-at-start must be true or false");
    CHECK(check("password-command", "secret-tool lookup pash alice").empty());
    CHECK(check("password-command", "a\nb") == "a value is one line, without control characters");
    CHECK(check("color", "never\x1b[31m").find("one line") != std::string::npos);
}

TEST_CASE("every key is described, and its value shown as .pash.conf would hold it")
{
    for (const ConfigKey& key : ConfigKeys())
    {
        CAPTURE(key.setting.key);
        CHECK(FindConfigKey(key.setting.key) == &key);
        CHECK_FALSE(key.setting.help.empty());
        CHECK(key.store);
        // The default is a value .pash.conf accepts, and storing it changes nothing: it is what an empty .pash.conf
        // gives.
        CHECK(CheckConfigValue(key, key.setting.defaultValue).empty());
        Config stored;
        key.store(stored, key.setting.defaultValue);
        CHECK(stored.autoLock == Config{}.autoLock);
        CHECK(stored.clipboardClear == Config{}.clipboardClear);
        CHECK(stored.unlockAtStart == Config{}.unlockAtStart);
        CHECK(stored.allowUserPlugins == Config{}.allowUserPlugins);
        CHECK(ConfigValue(Config{}, key) == key.setting.defaultValue);
    }
    CHECK_FALSE(FindConfigKey("colour"));

    // A value is shown as .pash.conf has it; a bad one leaves the default.
    std::vector<std::string> warnings;
    const Config config =
        ParseConfig("auto-lock = 3\ndisabled-plugins = a, b\nunlock-at-start = on\ncolor = pink\n", "x", warnings);
    CHECK(ConfigValue(config, *FindConfigKey("auto-lock")) == "3");
    CHECK(ConfigValue(config, *FindConfigKey("disabled-plugins")) == "a, b");
    CHECK(ConfigValue(config, *FindConfigKey("unlock-at-start")) == "on");
    CHECK(ConfigValue(config, *FindConfigKey("color")) == "auto");
    CHECK_FALSE(config.values.contains("color"));
}

TEST_CASE("ReadConfigText: nothing for a missing file, the text otherwise")
{
    pash::tests::TempDir dir;
    CHECK_FALSE(ReadConfigText(dir / ".pash.conf"));
    pash::tests::WriteFile(dir / ".pash.conf", "color = never\r\n");
    CHECK(ReadConfigText(dir / ".pash.conf") == "color = never\r\n");
}
