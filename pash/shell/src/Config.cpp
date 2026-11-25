#include "Config.h"

#include "ProfileStore.h"

#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Settings.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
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

std::optional<std::int64_t> ParseCount(std::string_view value, std::int64_t max)
{
    std::int64_t number = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
    if (error != std::errc() || end != value.data() + value.size() || number < 0 || number > max)
    {
        return std::nullopt;
    }
    return number;
}

using sdk::ParseBool;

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
 * @brief Set one key in a Config.
 * @return The problem with the value, or empty. An unknown key is a problem too.
 */
std::string Apply(Config& config, std::string_view key, std::string_view value)
{
    if (IsPluginKey(key))
    {
        config.pluginSettings.insert_or_assign(std::string(key), std::string(value));
    }
    else if (key == "default-profile")
    {
        if (value.empty())
        {
            config.defaultProfile.reset();
        }
        else if (ProfileStore::IsValidName(value))
        {
            config.defaultProfile = std::string(value);
        }
        else
        {
            return "'" + console::EscapeControls(value) + "' is not a valid profile name";
        }
    }
    else if (key == "color")
    {
        if (value == "auto" || value == "always" || value == "never")
        {
            config.color = std::string(value);
        }
        else
        {
            return "color must be auto, always or never";
        }
    }
    else if (key == "auto-lock")
    {
        if (const auto minutes = ParseCount(value, kMaxAutoLockMinutes))
        {
            config.autoLock = std::chrono::minutes(*minutes);
        }
        else
        {
            return "auto-lock must be a number of minutes from 0 to " + std::to_string(kMaxAutoLockMinutes);
        }
    }
    else if (key == "clipboard-clear")
    {
        if (const auto seconds = ParseCount(value, kMaxClipboardSeconds))
        {
            config.clipboardClear = std::chrono::seconds(*seconds);
        }
        else
        {
            return "clipboard-clear must be a number of seconds from 0 to " + std::to_string(kMaxClipboardSeconds);
        }
    }
    else if (key == "password-command")
    {
        if (value.empty())
        {
            config.passwordCommand.reset();
        }
        else
        {
            config.passwordCommand = std::string(value);
        }
    }
    else if (key == "unlock-at-start")
    {
        if (const auto unlock = ParseBool(value))
        {
            config.unlockAtStart = *unlock;
        }
        else
        {
            return "unlock-at-start must be true or false";
        }
    }
    else if (key == "allow-user-plugins")
    {
        if (const auto allow = ParseBool(value))
        {
            config.allowUserPlugins = *allow;
        }
        else
        {
            return "allow-user-plugins must be true or false";
        }
    }
    else if (key == "disabled-plugins")
    {
        config.disabledPlugins = ParseList(value);
    }
    else
    {
        return "unknown key '" + console::EscapeControls(key) + "'";
    }
    return {};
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

        if (std::string problem = Apply(config, key, value); !problem.empty())
        {
            warn(problem);
        }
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
    const std::string origin = file.filename().string();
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

constexpr ConfigKey kKeys[] = {
    { "default-profile", "", "Profile used when -u and PASH_USER are not given", false },
    { "color", "auto", "When to color output: auto (on a terminal), always or never", true },
    { "auto-lock", "10", "Minutes without input before the interactive shell locks the vault; 0: never", true },
    { "clipboard-clear", "30", "Seconds before a copied secret is cleared from the clipboard; 0: never", true },
    { "password-command", "", "Command whose output is the master password, e.g. secret-tool lookup pash alice",
      false },
    { "unlock-at-start", "false", "Ask for the master password when the interactive shell starts", false },
    { "allow-user-plugins", "false", "Load plugins from the plugins directory of the data home", false },
    { "disabled-plugins", "", "Plugins not to load, separated by commas", false },
};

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

std::span<const ConfigKey> ConfigKeys() noexcept
{
    return kKeys;
}

const ConfigKey* FindConfigKey(std::string_view name) noexcept
{
    for (const ConfigKey& key : kKeys)
    {
        if (key.name == name)
        {
            return &key;
        }
    }
    return nullptr;
}

bool IsPluginKey(std::string_view key) noexcept
{
    return key.find('.') != std::string_view::npos;
}

std::string ConfigValue(const Config& config, std::string_view key)
{
    if (IsPluginKey(key))
    {
        const auto found = config.pluginSettings.find(key);
        return found == config.pluginSettings.end() ? std::string() : found->second;
    }
    const auto boolean = [](bool value) { return std::string(value ? "true" : "false"); };
    if (key == "default-profile")
    {
        return config.defaultProfile.value_or("");
    }
    if (key == "color")
    {
        return config.color.value_or("auto");
    }
    if (key == "auto-lock")
    {
        return std::to_string(config.autoLock.count());
    }
    if (key == "clipboard-clear")
    {
        return std::to_string(config.clipboardClear.count());
    }
    if (key == "password-command")
    {
        return config.passwordCommand.value_or("");
    }
    if (key == "unlock-at-start")
    {
        return boolean(config.unlockAtStart);
    }
    if (key == "allow-user-plugins")
    {
        return boolean(config.allowUserPlugins);
    }
    if (key == "disabled-plugins")
    {
        std::string list;
        for (const std::string& name : config.disabledPlugins)
        {
            list += (list.empty() ? "" : ", ") + name;
        }
        return list;
    }
    return {};
}

std::string CheckConfigValue(std::string_view key, std::string_view value)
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
    Config scratch;
    return Apply(scratch, key, Trim(value));
}

std::vector<std::string> KeysInConfig(std::string_view text)
{
    std::vector<std::string> keys;
    while (!text.empty())
    {
        const std::size_t end = text.find('\n');
        if (const auto key = KeyOf(text.substr(0, end)))
        {
            keys.emplace_back(*key);
        }
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
    return keys;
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
