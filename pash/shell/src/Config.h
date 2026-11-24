/**
 * @file Config.h
 * @brief `<PASH_HOME>/pash.conf` (ARCHITECTURE.md §11.1).
 */

#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief The settings of pash.conf, with their defaults.
 */
struct Config
{
    std::optional<std::string> defaultProfile;  ///< default-profile
    std::optional<std::string> color;           ///< color: auto, always or never
    std::chrono::minutes autoLock{ 10 };        ///< auto-lock; 0 disables it
    std::chrono::seconds clipboardClear{ 30 };  ///< clipboard-clear; 0 disables it
    std::optional<std::string> passwordCommand; ///< password-command
    bool unlockAtStart = false;                 ///< unlock-at-start: ask for the master password when the REPL starts
    bool allowUserPlugins = false;              ///< allow-user-plugins
    std::vector<std::string> disabledPlugins;   ///< disabled-plugins, comma-separated
};

/**
 * @brief Parse the text of a pash.conf.
 * @details One `key = value` per line. Lines whose first non-blank character is `#` are comments, and blank lines are
 * ignored; a `#` anywhere else is part of the value. Keys and values are trimmed. Unknown keys, bad values, duplicate
 * keys and lines without `=` are reported as warnings ("<origin>:<line>: ...") and otherwise ignored: a mistake in
 * pash.conf never stops pash.
 * @param origin Names the file in warnings.
 */
Config ParseConfig(std::string_view text, std::string_view origin, std::vector<std::string>& warnings);

/**
 * @brief Read and parse a pash.conf. A missing file gives the defaults without a warning; an unreadable one gives the
 * defaults with a warning.
 */
Config LoadConfig(const std::filesystem::path& file, std::vector<std::string>& warnings);

} // namespace pash::shell
