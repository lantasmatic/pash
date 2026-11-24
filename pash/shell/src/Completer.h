/**
 * @file Completer.h
 * @brief Tab completion in the interactive shell (ARCHITECTURE.md §4.7, §9.9).
 */

#pragma once

#include "CommandRegistry.h"
#include "DispatchMode.h"
#include "ProfileStore.h"
#include "SessionImpl.h"

#include <pash/console/LineEditor.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace pash::shell
{

/**
 * @brief Completes a line from what the host knows: command names, the switches and subcommands of the cached argument
 * specs, and values by their sdk::ValueKind.
 * @details It never prompts, never takes a lock and never calls plugin code: vault paths and fields come from the
 * vault in memory, and only while it is unlocked. Candidates are quoted so that the tokenizer reads them back exactly.
 */
class Completer
{
public:
    Completer(const CommandRegistry& registry, const SessionImpl& session, const ProfileStore& profiles) noexcept;

    /**
     * @param line The whole line.
     * @param cursor The cursor, in bytes.
     * @param mode Where the line will run: decides which commands are offered.
     */
    console::Completion Complete(std::string_view line, std::size_t cursor, DispatchMode mode) const;

private:
    /**
     * @brief A word before the cursor with `$N` and `$NAME` expanded.
     * @param raw The word as typed, quotes included.
     * @param text The word as TokenizePartial() read it: the answer if `raw` does not expand.
     */
    std::string ExpandWord(std::string_view raw, const std::string& text) const;

    const CommandRegistry& _registry;
    const SessionImpl& _session;
    const ProfileStore& _profiles;
};

} // namespace pash::shell
