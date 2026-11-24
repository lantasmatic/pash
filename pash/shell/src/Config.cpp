#include "Config.h"

#include "ProfileStore.h"

#include <pash/console/Text.h>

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

std::optional<bool> ParseBool(std::string_view value)
{
    if (value == "true" || value == "yes" || value == "on" || value == "1")
    {
        return true;
    }
    if (value == "false" || value == "no" || value == "off" || value == "0")
    {
        return false;
    }
    return std::nullopt;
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

        if (key == "default-profile")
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
                warn("'" + console::EscapeControls(value) + "' is not a valid profile name");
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
                warn("color must be auto, always or never");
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
                warn("auto-lock must be a number of minutes from 0 to " + std::to_string(kMaxAutoLockMinutes));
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
                warn("clipboard-clear must be a number of seconds from 0 to " + std::to_string(kMaxClipboardSeconds));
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
                warn("unlock-at-start must be true or false");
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
                warn("allow-user-plugins must be true or false");
            }
        }
        else if (key == "disabled-plugins")
        {
            config.disabledPlugins = ParseList(value);
        }
        else
        {
            warn("unknown key '" + shownKey + "'");
        }
    }
    return config;
}

Config LoadConfig(const std::filesystem::path& file, std::vector<std::string>& warnings)
{
    std::error_code error;
    if (!std::filesystem::exists(file, error))
    {
        return {};
    }
    const std::string origin = file.filename().string();
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
    {
        warnings.push_back(origin + ": cannot be read; using the defaults");
        return {};
    }
    std::string text;
    text.resize(kMaxConfigSize + 1);
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(stream.gcount()));
    if (text.size() > kMaxConfigSize)
    {
        warnings.push_back(origin + ": larger than 1 MiB; using the defaults");
        return {};
    }
    return ParseConfig(text, origin, warnings);
}

} // namespace pash::shell
