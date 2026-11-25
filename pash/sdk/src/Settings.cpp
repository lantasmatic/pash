#include "pash/sdk/Settings.h"

#include "pash/sdk/Context.h"

#include <pash/console/Style.h>
#include <pash/console/Text.h>

#include <ostream>
#include <string>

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
    ctx.GetConsole().Err() << console::Styled{ "pash: warning:", console::styles::Warning } << " pash.conf: " << key
                           << " = '" << console::EscapeControls(*value) << "' is not true or false; "
                           << (fallback ? "true" : "false") << " applies\n";
    return fallback;
}

} // namespace pash::sdk
