/**
 * @file Session.h
 * @brief The state that lives across commands: current group, nested scope and `$N` results (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Export.h"

#include <pash/core/VaultPath.h>

#include <optional>
#include <string_view>
#include <vector>

namespace pash::sdk
{

/**
 * @brief Implemented by the shell. One-shot runs see a fresh session: the current group is the root and nothing is
 * remembered afterwards.
 */
class PASH_SDK_API Session
{
public:
    virtual ~Session();

    /**
     * @brief Whether the command runs in the interactive shell (the REPL or a nested scope) rather than one-shot.
     */
    virtual bool IsInteractive() const = 0;

    /**
     * @brief The current group. Always a group, the root by default.
     */
    virtual const core::VaultPath& Cwd() const = 0;

    /**
     * @brief The group that was current before the last SetCwd(), for `cd -`. The root at first.
     */
    virtual const core::VaultPath& PreviousCwd() const = 0;

    /**
     * @brief Change the current group. The caller checks that it is a group.
     */
    virtual void SetCwd(const core::VaultPath& path) = 0;

    /**
     * @brief Parse a path the user typed, relative to the current group (core::VaultPath::Parse).
     * @throws core::InvalidName If it is not a valid path.
     */
    virtual core::VaultPath Resolve(std::string_view userPath) const = 0;

    /**
     * @brief The entry of the nested `edit` scope (ARCHITECTURE.md §5.7), or nothing outside one.
     */
    virtual std::optional<core::VaultPath> Scope() const = 0;

    /**
     * @brief Number results for `$1`..`$N`. Paths only, never values (ARCHITECTURE.md §4.6). One-shot runs forget
     * them when they exit.
     */
    virtual void SetResults(std::vector<core::VaultPath> results) = 0;
};

} // namespace pash::sdk
