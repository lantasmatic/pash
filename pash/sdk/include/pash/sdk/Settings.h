/**
 * @file Settings.h
 * @brief Reading the plugin settings of pash.conf (Context::Setting(), ARCHITECTURE.md §11.1).
 */

#pragma once

#include "pash/sdk/Export.h"

#include <optional>
#include <string_view>

namespace pash::sdk
{

class Context;

/**
 * @brief A boolean the way pash.conf writes them: true, yes, on or 1, and false, no, off or 0.
 * @return Nothing for anything else.
 */
PASH_SDK_API std::optional<bool> ParseBool(std::string_view text) noexcept;

/**
 * @brief A boolean plugin setting: its value in pash.conf, or `fallback` when pash.conf does not set it.
 * @details A value that is not a boolean gives `fallback` too, with a warning on Err(): a mistake in pash.conf never
 * stops a command.
 */
PASH_SDK_API bool BoolSetting(Context& ctx, std::string_view key, bool fallback);

} // namespace pash::sdk
