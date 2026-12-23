/**
 * @file Config.h
 * @brief `~/.pash.conf` (ARCHITECTURE.md §11.1).
 */

#pragma once

#include <pash/sdk/ArgSpec.h>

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
 * @brief The settings of .pash.conf, with their defaults.
 */
struct Config
{
    std::optional<std::string> defaultHome;     ///< default-home
    std::optional<std::string> defaultProfile;  ///< default-profile
    std::optional<std::string> color;           ///< color: auto, always or never
    std::chrono::minutes autoLock{ 10 };        ///< auto-lock; 0 disables it
    std::chrono::seconds clipboardClear{ 30 };  ///< clipboard-clear; 0 disables it
    std::optional<std::string> passwordCommand; ///< password-command
    bool unlockAtStart = false;                 ///< unlock-at-start: ask for the master password when the REPL starts
    bool banner = true;                         ///< banner: print the banner when the REPL starts
    bool allowUserPlugins = false;              ///< allow-user-plugins
    std::vector<std::string> disabledPlugins;   ///< disabled-plugins, comma-separated

    /// Every key .pash.conf sets, with its value as written: pash's own once checked, and the plugins' (keys with a
    /// dot) unchecked, for Context::Setting().
    std::map<std::string, std::string, std::less<>> values;
};

/**
 * @brief Parse the text of a .pash.conf.
 * @param text The .pash.conf text.
 * @param warnings Receives one warning per problem; each names the origin and line.
 * @details One `key = value` per line. Lines whose first non-blank character is `#` are comments, and blank lines are
 * ignored; a `#` anywhere else is part of the value. Keys and values are trimmed. A key with a dot belongs to a plugin
 * and is kept as written, unchecked: plugins are not loaded yet. Unknown keys, bad values, duplicate keys and lines
 * without `=` are reported as warnings ("<origin>:<line>: ...") and otherwise ignored: a mistake in .pash.conf never
 * stops pash.
 * @param origin Names the file in warnings.
 */
Config ParseConfig(std::string_view text, std::string_view origin, std::vector<std::string>& warnings);

/**
 * @brief Read and parse a .pash.conf. A missing file gives the defaults without a warning; an unreadable one gives the
 * defaults with a warning.
 */
Config LoadConfig(const std::filesystem::path& file, std::vector<std::string>& warnings);

/**
 * @brief The text of a .pash.conf, or nothing if there is none.
 * @throws core::IoError If it cannot be read, or is larger than 1 MiB.
 */
std::optional<std::string> ReadConfigText(const std::filesystem::path& file);

/**
 * @brief A key of .pash.conf: one of pash's own, or a plugin setting as its command declares it. `config` treats both
 * the same way.
 */
struct ConfigKey
{
    /// The key, what it does, its default (as `config` shows it; empty for "none"), and the check of its values.
    sdk::SettingDef setting;

    /// Whether the running interactive shell applies a change at once, rather than at the next start. Plugin settings
    /// always are: they are read when used.
    bool live = true;

    /// For pash's own keys: put a value the check accepted into the typed fields of Config.
    std::function<void(Config&, std::string_view)> store;
};

/**
 * @brief pash's own keys, in the order `config` lists them.
 */
std::span<const ConfigKey> ConfigKeys();

/**
 * @return Null for an unknown key, and for every plugin key.
 */
const ConfigKey* FindConfigKey(std::string_view name);

/**
 * @brief Whether a key of .pash.conf belongs to a plugin: it has a dot.
 */
bool IsPluginKey(std::string_view key) noexcept;

/**
 * @brief A key's value: what .pash.conf sets, as written, or else its default.
 */
std::string ConfigValue(const Config& config, const ConfigKey& key);

/**
 * @brief Check a value before it is written to .pash.conf.
 * @return What is wrong with it, as a sentence that names the key, or empty. A value is one line of UTF-8 without
 * control characters; then the key's own check applies. A check that throws is a problem too.
 */
std::string CheckConfigValue(const ConfigKey& key, std::string_view value);

/**
 * @brief The text of a .pash.conf with one key set, or removed.
 * @param text The .pash.conf text.
 * @param key The key to set or remove.
 * @details Every other line stays byte for byte: comments, blank lines, other keys and even lines pash does not
 * understand. A key set more than once keeps only its last line, which gets the new value. A key not there yet is
 * appended. Lines end the way the file's do (LF, or CRLF).
 * @param value The new value, already checked (CheckConfigValue()); nothing removes the key.
 */
std::string EditConfigText(std::string_view text, std::string_view key, std::optional<std::string_view> value);

} // namespace pash::shell
