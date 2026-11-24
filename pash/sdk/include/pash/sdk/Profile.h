/**
 * @file Profile.h
 * @brief What a command with Profile access learns about the profile (ARCHITECTURE.md §5.1).
 */

#pragma once

#include <filesystem>
#include <string>

namespace pash::sdk
{

/**
 * @brief The resolved profile of one dispatch.
 */
struct ProfileInfo
{
    std::string name;                ///< e.g. "alice"
    std::filesystem::path directory; ///< <PASH_HOME>/vault/<name>
    std::filesystem::path vaultFile; ///< <directory>/pash.db, encrypted
};

} // namespace pash::sdk
