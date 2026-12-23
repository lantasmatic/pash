/**
 * @file Session.h
 * @brief The state that lives across commands: current group, nested scope and the results `$0`..`$9`
 * (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Export.h"

#include <pash/core/VaultPath.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace pash::sdk
{

/**
 * @brief How many results a session keeps: `$0` to `$9`.
 */
inline constexpr std::size_t kResultCount = 10;

/**
 * @brief Implemented by the shell. One-shot runs see a fresh session: the current group is the root and nothing is
 * remembered afterwards.
 * @ingroup sdk_api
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
     * @brief The entry a nested shell is scoped to (Services::RunNested(), ARCHITECTURE.md §5.7), or nothing outside
     * one.
     */
    virtual std::optional<core::VaultPath> Scope() const = 0;

    /**
     * @brief Keep nodes as the results `$0`, `$1`, ... (`ls`, `find`).
     * @details The first kResultCount replace `$0` onwards; the slots after them keep what they held, so a short list
     * leaves the rest of a longer one. An empty list changes nothing. One-shot runs forget results when they exit.
     */
    virtual void SetPathResults(std::vector<core::VaultPath> results) = 0;

    /**
     * @brief Keep values as the results `$0`, `$1`, ... (`generate`), the same way as SetPathResults().
     * @details The session copies them into wiped memory, and wipes them on `flush`, `lock`, auto-lock and exit.
     */
    virtual void SetValueResults(std::span<const std::string_view> values) = 0;

    /**
     * @brief Lock the vault when this command ends, as auto-lock does at the prompt: for a command that gave up
     * waiting for a key (Context::IdleTimeout()). The host locks once the command's own lock and transaction are
     * gone, so the command should end without changes.
     */
    virtual void RequestLock() = 0;

    /**
     * @brief Keep a value in wiped memory at `index` (0 to 9), or clear that slot with std::nullopt.
     */
    virtual void SetValueResult(std::size_t index, std::optional<std::string_view> value) = 0;
};

} // namespace pash::sdk
