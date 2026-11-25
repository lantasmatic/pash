/**
 * @file Config.h
 * @brief `<PASH_HOME>/pash.conf` (ARCHITECTURE.md §11.1).
 */

#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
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

    /// Every key with a dot, as written: settings of plugins, which pash never checks (Context::Setting()).
    std::map<std::string, std::string, std::less<>> pluginSettings;
};

/**
 * @brief Parse the text of a pash.conf.
 * @details One `key = value` per line. Lines whose first non-blank character is `#` are comments, and blank lines are
 * ignored; a `#` anywhere else is part of the value. Keys and values are trimmed. A key with a dot belongs to a plugin
 * and is kept as written, unchecked (Config::pluginSettings). Unknown keys, bad values, duplicate keys and lines
 * without `=` are reported as warnings ("<origin>:<line>: ...") and otherwise ignored: a mistake in pash.conf never
 * stops pash.
 * @param origin Names the file in warnings.
 */
Config ParseConfig(std::string_view text, std::string_view origin, std::vector<std::string>& warnings);

/**
 * @brief Read and parse a pash.conf. A missing file gives the defaults without a warning; an unreadable one gives the
 * defaults with a warning.
 */
Config LoadConfig(const std::filesystem::path& file, std::vector<std::string>& warnings);

/**
 * @brief The text of a pash.conf, or nothing if there is none.
 * @throws core::IoError If it cannot be read, or is larger than 1 MiB.
 */
std::optional<std::string> ReadConfigText(const std::filesystem::path& file);

/**
 * @brief A key of pash.conf, as `config` describes it.
 */
struct ConfigKey
{
    std::string_view name;
    std::string_view defaultValue; ///< As `config` shows it; empty for "none".
    std::string_view help;
    bool live; ///< Whether the running interactive shell applies a change at once, rather than at the next start.
};

/**
 * @brief Every key, in the order `config` lists them.
 */
std::span<const ConfigKey> ConfigKeys() noexcept;

/**
 * @return Null for an unknown key.
 */
const ConfigKey* FindConfigKey(std::string_view name) noexcept;

/**
 * @brief Whether a key of pash.conf belongs to a plugin: it has a dot.
 */
bool IsPluginKey(std::string_view key) noexcept;

/**
 * @brief A key's value in a Config, as it would be written in pash.conf (e.g. "10" for auto-lock). For a plugin key,
 * what pash.conf has, or empty.
 */
std::string ConfigValue(const Config& config, std::string_view key);

/**
 * @brief Check a value the way ParseConfig() reads it.
 * @return What is wrong with it, or empty. Line breaks and control characters are always wrong: a value is one line.
 * Anything else goes for a plugin key.
 */
std::string CheckConfigValue(std::string_view key, std::string_view value);

/**
 * @brief The keys set in a pash.conf text, valid or not, in no particular order.
 */
std::vector<std::string> KeysInConfig(std::string_view text);

/**
 * @brief The text of a pash.conf with one key set, or removed.
 * @details Every other line stays byte for byte: comments, blank lines, other keys and even lines pash does not
 * understand. A key set more than once keeps only its last line, which gets the new value. A key not there yet is
 * appended. Lines end the way the file's do (LF, or CRLF).
 * @param value The new value, already checked (CheckConfigValue()); nothing removes the key.
 */
std::string EditConfigText(std::string_view text, std::string_view key, std::optional<std::string_view> value);

} // namespace pash::shell
