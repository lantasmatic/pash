/**
 * @file Paths.h
 * @brief Where pash keeps its data (ARCHITECTURE.md §11.1).
 */

#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace pash::shell
{

/**
 * @brief Which rule chose the data home.
 */
enum class HomeSource : std::uint8_t
{
    Option,      ///< --home
    Environment, ///< PASH_HOME
    Config,      ///< default-home in the active configuration
    Default,     ///< the operating system's default
};

std::string_view ToString(HomeSource source) noexcept;

struct DataHome
{
    std::filesystem::path directory; ///< Absolute and normalised.
    HomeSource source = HomeSource::Default;
};

/**
 * @brief Resolve the data home: `--home`, then PASH_HOME, default-home, then the OS default.
 * The first match wins. Nothing is created.
 * @param option The value of `--home`, if given.
 * @param env The environment (PASH_HOME, and what the OS default needs).
 * @param configured The configured path, already expanded.
 * @throws sdk::Error If no rule applies, for example when HOME is unset.
 */
DataHome ResolveHome(const std::optional<std::filesystem::path>& option, const platform::EnvironmentLookup& env,
                     const std::optional<std::filesystem::path>& configured = std::nullopt);

/// Expand default-home relative to the config directory, except for ~ which denotes the user home.
std::filesystem::path ExpandHome(std::string_view value, const std::filesystem::path& configDirectory,
                                 const std::optional<std::filesystem::path>& userHome);

/**
 * @brief `<home>/vault`: one directory per profile.
 */
std::filesystem::path VaultRoot(const std::filesystem::path& home);

/**
 * @brief `<home>/plugins`: user plugins, loaded only with `allow-user-plugins = true`.
 */
std::filesystem::path UserPluginDir(const std::filesystem::path& home);

/// Choose --config, PASH_CONFIG or ~/.pash.conf. Empty if no user home or override is available.
std::filesystem::path ResolveConfig(const std::optional<std::filesystem::path>& option,
                                    const platform::EnvironmentLookup& env,
                                    const std::optional<std::filesystem::path>& userHome);

/**
 * @brief Create a directory and the parents it lacks, each one only its owner can use. Existing ones stay as they are.
 * @details std::filesystem::create_directories() would give new parents the umask's mode, and the data home should be
 * private all the way down.
 * @throws core::IoError If one cannot be created, or exists as something else.
 */
void CreatePrivateDirectories(const std::filesystem::path& directory);

} // namespace pash::shell
