/**
 * @file Context.h
 * @brief What a running command can reach (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/Export.h"
#include "pash/sdk/Profile.h"
#include "pash/sdk/Services.h"
#include "pash/sdk/Session.h"

#include <pash/console/Console.h>
#include <pash/core/Vault.h>

#include <string_view>

namespace pash::sdk
{

/**
 * @brief Implemented by the shell, one per dispatch. Grants exactly the access the host resolved.
 * @details The accessors that need an access level throw sdk::AccessDenied when the command was granted less. That
 * is a bug in the plugin, which declared too low a level (CommandInfo::access, Command::Required()).
 */
class PASH_SDK_API Context
{
public:
    virtual ~Context();

    /**
     * @brief The access level granted to this invocation.
     */
    virtual Access Granted() const = 0;

    /**
     * @brief Output streams for data (Out) and diagnostics (Err), and the terminal for prompts.
     */
    virtual console::Console& GetConsole() = 0;

    /**
     * @brief The current group, the nested scope and `$N` results. Available at every level.
     */
    virtual Session& GetSession() = 0;

    /**
     * @brief The clipboard and nested shells. Available at every level.
     */
    virtual Services& GetServices() = 0;

    /**
     * @brief The resolved profile. Needs Access::Profile.
     */
    virtual const ProfileInfo& GetProfile() = 0;

    /**
     * @brief The unlocked vault, read-only. Needs Access::Read.
     */
    virtual const core::Vault& GetVault() = 0;

    /**
     * @brief The unlocked vault, inside the host's transaction: saved if the command succeeds, rolled back otherwise.
     * Needs Access::Write.
     */
    virtual core::Vault& EditVault() = 0;

    /**
     * @brief Ask a yes-or-no question before doing something that cannot be undone. The default answer is no.
     * @details Returns true at once when the user passed `--yes`. Otherwise it asks on the terminal.
     * @throws sdk::Error With ExitCode::NeedsInteraction if there is no terminal and no `--yes`.
     * @throws console::InterruptedError If the user pressed Ctrl-C.
     */
    virtual bool Confirm(std::string_view question) = 0;
};

} // namespace pash::sdk
