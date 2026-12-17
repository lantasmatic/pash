/**
 * @file Form.h
 * @brief `edit ENTRY` on a terminal: a form of the entry's fields and its note (ARCHITECTURE.md §5.7).
 */

#pragma once

#include <pash/core/Node.h>
#include <pash/core/VaultPath.h>
#include <pash/sdk/ExitCode.h>

namespace pash::sdk
{
class Context;
} // namespace pash::sdk

namespace edit
{

/**
 * @brief Edit an entry in a form, and save it all at once, or nothing.
 * @details Every change is made to a draft; leaving asks whether to save it. The command holds the vault for writing
 * while the form is open. After Context::IdleTimeout() without a key, the form gives up without saving and asks for
 * the vault to be locked.
 * @param ctx The command context; the vault stays held for writing while the form is open.
 * @param path The vault path of the entry being edited.
 * @param entry The entry, or null for one that does not exist yet: saving creates it.
 * @throws sdk::Error If the terminal cannot draw the form.
 */
pash::sdk::ExitCode RunForm(pash::sdk::Context& ctx, const pash::core::VaultPath& path, const pash::core::Entry* entry);

} // namespace edit
