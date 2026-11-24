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
    Portable,    ///< a vault/ directory next to the executable
    Default,     ///< the operating system's default
};

std::string_view ToString(HomeSource source) noexcept;

struct DataHome
{
    std::filesystem::path directory; ///< Absolute and normalised.
    HomeSource source = HomeSource::Default;
};

/**
 * @brief Resolve the data home: `--home`, then PASH_HOME, then portable mode, then the OS default. The first that
 * applies wins. Nothing is created.
 * @param option The value of `--home`, if given.
 * @param env The environment (PASH_HOME, and what the OS default needs).
 * @param executableDirectory The directory of the pash executable, for portable mode.
 * @throws sdk::Error If no rule applies, for example when HOME is unset.
 */
DataHome ResolveHome(const std::optional<std::filesystem::path>& option, const platform::EnvironmentLookup& env,
                     const std::filesystem::path& executableDirectory);

/**
 * @brief `<home>/vault`: one directory per profile.
 */
std::filesystem::path VaultRoot(const std::filesystem::path& home);

/**
 * @brief `<home>/plugins`: user plugins, loaded only with `allow-user-plugins = true`.
 */
std::filesystem::path UserPluginDir(const std::filesystem::path& home);

/**
 * @brief `<home>/pash.conf`.
 */
std::filesystem::path ConfigFile(const std::filesystem::path& home);

/**
 * @brief Create a directory and the parents it lacks, each one only its owner can use. Existing ones stay as they are.
 * @details std::filesystem::create_directories() would give new parents the umask's mode, and the data home should be
 * private all the way down.
 * @throws core::IoError If one cannot be created, or exists as something else.
 */
void CreatePrivateDirectories(const std::filesystem::path& directory);

} // namespace pash::shell
