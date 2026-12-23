#include "pash/sdk/Settings.h"

#include "pash/sdk/Context.h"

#include <pash/console/Style.h>
#include <pash/console/Text.h>

#include <algorithm>
#include <charconv>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>

namespace pash::sdk
{

std::optional<bool> ParseBool(std::string_view text) noexcept
{
    if (text == "true" || text == "yes" || text == "on" || text == "1")
    {
        return true;
    }
    if (text == "false" || text == "no" || text == "off" || text == "0")
    {
        return false;
    }
    return std::nullopt;
}

bool BoolSetting(Context& ctx, std::string_view key, bool fallback)
{
    const std::optional<std::string> value = ctx.Setting(key);
    if (!value)
    {
        return fallback;
    }
    if (const std::optional<bool> parsed = ParseBool(*value))
    {
        return *parsed;
    }
    ctx.GetConsole().Err() << console::Styled{ "pash: warning:", console::styles::Warning } << " .pash.conf: " << key
                           << " = '" << console::EscapeControls(*value) << "' is not true or false; "
                           << (fallback ? "true" : "false") << " applies\n";
    return fallback;
}

namespace check
{

SettingCheck Boolean()
{
    return [](std::string_view value) { return ParseBool(value) ? std::string() : "must be true or false"; };
}

SettingCheck Integer(std::int64_t min, std::int64_t max)
{
    return [min, max](std::string_view value) {
        std::int64_t number = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
        if (error == std::errc() && end == value.data() + value.size() && number >= min && number <= max)
        {
            return std::string();
        }
        return "must be a whole number from " + std::to_string(min) + " to " + std::to_string(max);
    };
}

SettingCheck OneOf(std::vector<std::string> words)
{
    return [words = std::move(words)](std::string_view value) {
        if (std::find(words.begin(), words.end(), value) != words.end())
        {
            return std::string();
        }
        std::string list;
        for (std::size_t i = 0; i < words.size(); ++i)
        {
            list += (i == 0 ? "" : i + 1 == words.size() ? " or " : ", ") + words[i];
        }
        return "must be " + list;
    };
}

} // namespace check

} // namespace pash::sdk
