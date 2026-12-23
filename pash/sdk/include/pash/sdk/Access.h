/**
 * @file Access.h
 * @brief Access levels and command flags (ARCHITECTURE.md §5.1, §5.2).
 */

#pragma once

#include "pash/sdk/Export.h"

#include <cstdint>
#include <string_view>

namespace pash::sdk
{

/**
 * @brief What a command may reach.
 * @details Levels are ordered; each one implies the levels below it. A command declares a minimum level, and an
 * invocation may raise it after parsing its arguments (Command::Required()). The host decides from the level
 * whether to resolve a profile and whether to unlock the vault.
 * @ingroup sdk_api
 */
enum class Access : std::uint8_t
{
    None,    ///< Nothing: console and services only.
    Profile, ///< A resolved profile; the vault stays locked.
    Read,    ///< The unlocked vault, read-only.
    Write,   ///< The unlocked vault inside a transaction; saved after success.
};

/**
 * @brief Flags that refine how the host runs a command. Combine with bitwise or.
 */
namespace CommandFlag
{
enum : std::uint32_t
{
    None = 0,
    Interactive = 1u << 0,   ///< Needs a terminal.
    ReplOnly = 1u << 1,      ///< Meaningless outside the interactive shell.
    Destructive = 1u << 2,   ///< Confirm on a terminal, otherwise require --yes.
    Reauth = 1u << 3,        ///< Always re-enter the master password.
    ModifiesFiles = 1u << 4, ///< At Profile level, take the exclusive lock.
    EntryScoped = 1u << 5,   ///< Offered in a nested shell scoped to an entry (Services::RunNested()).
    Hidden = 1u << 6,        ///< Not listed by `help`.
};
} // namespace CommandFlag

/**
 * @brief The lowercase name of an access level, e.g. "read".
 */
PASH_SDK_API std::string_view ToString(Access access) noexcept;

} // namespace pash::sdk
