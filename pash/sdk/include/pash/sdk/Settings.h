/**
 * @file Settings.h
 * @brief Reading the plugin settings of .pash.conf (Context::Setting(), ARCHITECTURE.md §11.1).
 */

#pragma once

#include "pash/sdk/ArgSpec.h"
#include "pash/sdk/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::sdk
{

class Context;

/**
 * @brief A boolean the way .pash.conf writes them: true, yes, on or 1, and false, no, off or 0.
 * @return Nothing for anything else.
 */
PASH_SDK_API std::optional<bool> ParseBool(std::string_view text) noexcept;

/**
 * @brief A boolean plugin setting: its value in .pash.conf, or `fallback` when .pash.conf does not set it.
 * @details A value that is not a boolean gives `fallback` too, with a warning on Err(): a mistake in .pash.conf never
 * stops a command.
 */
PASH_SDK_API bool BoolSetting(Context& ctx, std::string_view key, bool fallback);

/**
 * @brief The usual checks of a setting's value (SettingCheck), for ArgSpec::Setting(). pash uses them for its own keys.
 */
namespace check
{

/**
 * @brief A boolean, as ParseBool() reads it: "must be true or false" otherwise.
 */
PASH_SDK_API SettingCheck Boolean();

/**
 * @brief A whole number from min to max: "must be a whole number from 0 to 9" otherwise.
 */
PASH_SDK_API SettingCheck Integer(std::int64_t min, std::int64_t max);

/**
 * @brief One of a few words: "must be auto, always or never" otherwise.
 */
PASH_SDK_API SettingCheck OneOf(std::vector<std::string> words);

} // namespace check

} // namespace pash::sdk
