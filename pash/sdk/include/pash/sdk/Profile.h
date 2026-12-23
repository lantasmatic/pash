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
 * @ingroup sdk_api
 */
struct ProfileInfo
{
    std::string name;                ///< e.g. "alice"
    std::filesystem::path directory; ///< &lt;PASH_HOME&gt;/vault/&lt;name&gt;
    std::filesystem::path vaultFile; ///< &lt;directory&gt;/pash.db, encrypted
};

} // namespace pash::sdk
