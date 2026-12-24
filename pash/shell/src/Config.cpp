#include "Config.h"

#include "ProfileStore.h"

#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Settings.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <exception>
#include <fstream>
#include <set>
#include <system_error>

namespace pash::shell
{

namespace
{

constexpr std::size_t kMaxConfigSize = std::size_t{ 1 } << 20;
constexpr std::int64_t kMaxAutoLockMinutes = 7 * 24 * 60;   // a week
constexpr std::int64_t kMaxClipboardSeconds = 24 * 60 * 60; // a day

std::string_view Trim(std::string_view text)
{
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
    while (!text.empty() && blank(text.front()))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && blank(text.back()))
    {
        text.remove_suffix(1);
    }
    return text;
}

std::int64_t Count(std::string_view value) noexcept
{
    std::int64_t number = 0;
    std::from_chars(value.data(), value.data() + value.size(), number); // checked before
    return number;
}

std::optional<std::string> Optional(std::string_view value)
{
    return value.empty() ? std::nullopt : std::optional<std::string>(value);
}

std::vector<std::string> ParseList(std::string_view value)
{
    std::vector<std::string> items;
    while (true)
    {
        const std::size_t comma = value.find(',');
        const std::string_view item = Trim(value.substr(0, comma));
        if (!item.empty())
        {
            items.emplace_back(item);
        }
        if (comma == std::string_view::npos)
        {
            break;
        }
        value.remove_prefix(comma + 1);
    }
    return items;
}

/**
 * @brief pash's own keys: what each one means, how its values are checked, and where a value goes in Config.
 */
const std::vector<ConfigKey>& Keys()
{
    using sdk::SettingDef;
    namespace check = sdk::check;
    static const std::vector<ConfigKey> keys = {
        { .setting = SettingDef{ .key = "default-home",
                                 .help = "Default data directory (relative to the config file, ~ means your user home)",
                                 .defaultValue = "",
                                 .check = {} },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.defaultHome = Optional(value); } },
        { .setting = SettingDef{ .key = "default-profile",
                                 .help = "Profile used when -u and PASH_USER are not given",
                                 .defaultValue = "",
                                 .check =
                                     [](std::string_view value) {
                                         return value.empty() || ProfileStore::IsValidName(value)
                                                    ? std::string()
                                                    : "must be a valid profile name";
                                     } },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.defaultProfile = Optional(value); } },
        { .setting = SettingDef{ .key = "color",
                                 .help = "When to color output: auto (on a terminal), always or never",
                                 .defaultValue = "auto",
                                 .check = check::OneOf({ "auto", "always", "never" }) },
          .live = true,
          .store = [](Config& config, std::string_view value) { config.color = std::string(value); } },
        { .setting = SettingDef{ .key = "auto-lock",
                                 .help = "Minutes without input before the interactive shell locks the vault; 0: never",
                                 .defaultValue = "10",
                                 .check = check::Integer(0, kMaxAutoLockMinutes) },
          .live = true,
          .store = [](Config& config,
                      std::string_view value) { config.autoLock = std::chrono::minutes(Count(value)); } },
        { .setting = SettingDef{ .key = "clipboard-clear",
                                 .help = "Seconds before a copied secret is cleared from the clipboard; 0: never",
                                 .defaultValue = "30",
                                 .check = check::Integer(0, kMaxClipboardSeconds) },
          .live = true,
          .store = [](Config& config,
                      std::string_view value) { config.clipboardClear = std::chrono::seconds(Count(value)); } },
        { .setting =
              SettingDef{ .key = "password-command",
                          .help = "Command whose output is the master password, e.g. secret-tool lookup pash alice",
                          .defaultValue = "",
                          .check = {} },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.passwordCommand = Optional(value); } },
        { .setting = SettingDef{ .key = "unlock-at-start",
                                 .help = "Ask for the master password when the interactive shell starts",
                                 .defaultValue = "false",
                                 .check = check::Boolean() },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.unlockAtStart = *sdk::ParseBool(value); } },
        { .setting = SettingDef{ .key = "banner",
                                 .help = "Show the banner when the interactive shell starts",
                                 .defaultValue = "true",
                                 .check = check::Boolean() },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.banner = *sdk::ParseBool(value); } },
        { .setting = SettingDef{ .key = "allow-user-plugins",
                                 .help = "Load plugins from the plugins directory of the data home",
                                 .defaultValue = "false",
                                 .check = check::Boolean() },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.allowUserPlugins = *sdk::ParseBool(value); } },
        { .setting = SettingDef{ .key = "disabled-plugins",
                                 .help = "Plugins not to load, separated by commas",
                                 .defaultValue = "",
                                 .check = {} },
          .live = false,
          .store = [](Config& config, std::string_view value) { config.disabledPlugins = ParseList(value); } },
    };
    return keys;
}

/**
 * @brief What the key's own check says about a value, as a sentence that names the key, or empty.
 */
std::string Check(const ConfigKey& key, std::string_view value)
{
    if (!key.setting.check)
    {
        return {};
    }
    std::string problem;
    try
    {
        problem = key.setting.check(value);
    }
    catch (const std::exception& e)
    {
        problem = std::string("could not be checked: ") + e.what();
    }
    return problem.empty() ? problem : key.setting.key + " " + problem;
}

} // namespace

Config ParseConfig(std::string_view text, std::string_view origin, std::vector<std::string>& warnings)
{
    Config config;
    std::set<std::string, std::less<>> seen;
    std::size_t lineNumber = 0;

    while (!text.empty())
    {
        ++lineNumber;
        const std::size_t end = text.find('\n');
        const std::string_view line = Trim(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);

        const auto warn = [&](const std::string& message) {
            warnings.push_back(std::string(origin) + ":" + std::to_string(lineNumber) + ": " + message);
        };

        if (line.empty() || line.front() == '#')
        {
            continue;
        }
        if (!console::IsValidUtf8(line))
        {
            warn("not valid UTF-8; line ignored");
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos)
        {
            warn("expected 'key = value'; line ignored");
            continue;
        }
        const std::string_view key = Trim(line.substr(0, equals));
        const std::string_view value = Trim(line.substr(equals + 1));
        const std::string shownKey = console::EscapeControls(key);

        if (!seen.insert(std::string(key)).second)
        {
            warn("'" + shownKey + "' is set again; the last value wins");
        }

        if (const ConfigKey* known = FindConfigKey(key))
        {
            if (std::string problem = Check(*known, value); !problem.empty())
            {
                warn(problem); // and the value before stays
                continue;
            }
            known->store(config, value);
        }
        else if (!IsPluginKey(key))
        {
            warn("unknown key '" + shownKey + "'");
            continue;
        }
        config.values.insert_or_assign(std::string(key), std::string(value));
    }
    return config;
}

std::optional<std::string> ReadConfigText(const std::filesystem::path& file)
{
    std::error_code error;
    if (!std::filesystem::exists(file, error))
    {
        return std::nullopt;
    }
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
    {
        throw core::IoError("cannot be read");
    }
    std::string text;
    text.resize(kMaxConfigSize + 1);
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(stream.gcount()));
    if (text.size() > kMaxConfigSize)
    {
        throw core::IoError("larger than 1 MiB");
    }
    return text;
}

Config LoadConfig(const std::filesystem::path& file, std::vector<std::string>& warnings)
{
    const auto name = file.filename().u8string();
    const std::string origin = console::EscapeControls(std::string(name.begin(), name.end()));
    try
    {
        const std::optional<std::string> text = ReadConfigText(file);
        return text ? ParseConfig(*text, origin, warnings) : Config{};
    }
    catch (const core::IoError& e)
    {
        warnings.push_back(origin + ": " + e.what() + "; using the defaults");
        return {};
    }
}

namespace
{

/**
 * @brief The key a line sets, or nothing for comments, blank lines and lines without '='.
 */
std::optional<std::string_view> KeyOf(std::string_view line)
{
    line = Trim(line);
    if (line.empty() || line.front() == '#')
    {
        return std::nullopt;
    }
    const std::size_t equals = line.find('=');
    if (equals == std::string_view::npos)
    {
        return std::nullopt;
    }
    return Trim(line.substr(0, equals));
}

} // namespace

std::span<const ConfigKey> ConfigKeys()
{
    return Keys();
}

const ConfigKey* FindConfigKey(std::string_view name)
{
    const std::vector<ConfigKey>& keys = Keys();
    const auto found =
        std::find_if(keys.begin(), keys.end(), [name](const ConfigKey& key) { return key.setting.key == name; });
    return found == keys.end() ? nullptr : &*found;
}

bool IsPluginKey(std::string_view key) noexcept
{
    return key.find('.') != std::string_view::npos;
}

std::string ConfigValue(const Config& config, const ConfigKey& key)
{
    const auto found = config.values.find(key.setting.key);
    return found == config.values.end() ? key.setting.defaultValue : found->second;
}

std::string CheckConfigValue(const ConfigKey& key, std::string_view value)
{
    for (const char c : value)
    {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7f)
        {
            return "a value is one line, without control characters";
        }
    }
    if (!console::IsValidUtf8(value))
    {
        return "not valid UTF-8";
    }
    return Check(key, Trim(value));
}

std::string EditConfigText(std::string_view text, std::string_view key, std::optional<std::string_view> value)
{
    // Split into lines, each with its line break, so that they can be put back exactly.
    std::vector<std::string_view> lines;
    for (std::string_view rest = text; !rest.empty();)
    {
        const std::size_t end = rest.find('\n');
        const std::size_t length = end == std::string_view::npos ? rest.size() : end + 1;
        lines.push_back(rest.substr(0, length));
        rest.remove_prefix(length);
    }
    const bool crlf =
        std::any_of(lines.begin(), lines.end(), [](std::string_view line) { return line.ends_with("\r\n"); });
    const std::string newline = crlf ? "\r\n" : "\n";

    std::optional<std::size_t> last;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (KeyOf(lines[i]) == key)
        {
            last = i;
        }
    }

    std::string result;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (KeyOf(lines[i]) != key)
        {
            result += lines[i];
        }
        else if (value && i == *last)
        {
            const bool ended = lines[i].ends_with('\n');
            result += std::string(key) + " = " + std::string(Trim(*value));
            result += ended ? (lines[i].ends_with("\r\n") ? "\r\n" : "\n") : "";
        }
    }
    if (value && !last)
    {
        if (!result.empty() && !result.ends_with('\n'))
        {
            result += newline;
        }
        result += std::string(key) + " = " + std::string(Trim(*value)) + newline;
    }
    return result;
}

} // namespace pash::shell
