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

#include <pash/console/ConsoleIO.h>
#include <pash/core/Vault.h>
#include <pash/core/VaultHeader.h>

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace pash::sdk
{

/**
 * @brief Another copy of the open vault, decrypted (Context::OpenVaultCopy()).
 * @ingroup sdk_api
 */
struct VaultCopy
{
    core::Vault vault;            ///< Independent tree. Changes here do not edit the open vault.
    core::VaultHeader header;     ///< Header of the supplied copy.
    bool currentPassword = false; ///< whether it was saved with the current master password, under any salt
};

/**
 * @brief Implemented by the shell, one per dispatch. Grants exactly the access the host resolved.
 * @details The accessors that need an access level throw sdk::AccessDenied when the command was granted less. That
 * is a bug in the plugin, which declared too low a level (CommandInfo::access, Command::Required()).
 * @warning Borrow the context and its references only for this dispatch. In particular, never
 * cache decrypted data or retain references across commands.
 * @see Command::Required(), Access, AfterSave()
 * @ingroup sdk_api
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
     * @return A borrowed tree. Use paths to look up fields again after editing an entry.
     * @throws AccessDenied If the command lacks write access.
     * @throws std::logic_error If called during an AfterSave() callback.
     */
    virtual core::Vault& EditVault() = 0;

    /**
     * @brief Ask a yes-or-no question before doing something that cannot be undone. The default answer is no.
     * @details Returns true at once when the user passed `--yes`. Otherwise it asks on the terminal.
     * @throws sdk::Error With ExitCode::NeedsInteraction if there is no terminal and no `--yes`.
     * @throws console::InterruptedError If the user pressed Ctrl-C.
     */
    virtual bool Confirm(std::string_view question) = 0;

    /**
     * @brief A plugin setting, as .pash.conf has it: the line `<plugin>.<name> = value` (ARCHITECTURE.md §11.1).
     * @details pash keeps these lines as they are written and never checks them: the plugin checks what it reads
     * (sdk::BoolSetting()), and documents its settings with ArgSpec::Setting(). Only keys with a dot can be read, so
     * pash's own settings stay out of reach. Read at each call: a change made with `config` applies at once.
     * @return The value, or nothing if .pash.conf does not set the key.
     */
    virtual std::optional<std::string> Setting(std::string_view key) const = 0;

    /**
     * @brief How long a command that waits for keys (a form) may wait for the next one: the shell's auto-lock. After
     * that it should give up, discarding what was not saved, and call Session::RequestLock().
     * @return Nothing when auto-lock is off.
     */
    virtual std::optional<std::chrono::milliseconds> IdleTimeout() const = 0;

    /**
     * @brief Open another copy of the vault, held in memory, such as a version of it in git. Needs Access::Read.
     * @details With the vault's own key when the copy was saved under the same password setting; else with a key this
     * command opened another copy with; else the master password it was saved with is asked for, naming `origin`
     * ("Master password of 'alice' on origin/main"), while the command keeps its lock. Nothing of the copy is saved.
     * @param file Complete encrypted vault bytes, including the header.
     * @param origin User-facing label for the password prompt, for example a Git branch.
     * @return An independent decrypted tree with its header and password match status.
     * @throws core::FormatError If the container format is invalid.
     * @throws core::AuthError If authentication fails.
     * @throws sdk::Error With ExitCode::NeedsInteraction if a prompt is required but unavailable.
     * @throws console::InterruptedError If the user interrupts the prompt.
     */
    virtual VaultCopy OpenVaultCopy(std::span<const std::byte> file, std::string_view origin) = 0;

    /**
     * @brief Run `action` once the host has saved this command's changes, or found none to save, still under the
     * command's lock: for what must follow the save, such as committing the file it wrote. Needs Access::Write.
     * @details Actions run in the order they were given. None runs if the command fails or throws, or if the save
     * fails, so nothing outside the vault may change before it. An action must not change the vault: EditVault()
     * throws inside it. If it throws, that is the command's failure, but the vault stays saved, so its message
     * should say so.
     * @param action Deferred work. Capture local data by value because Run() returns before this executes.
     * @throws std::logic_error If called from another deferred action.
     * @see EditVault()
     */
    virtual void AfterSave(std::function<void()> action) = 0;
};

} // namespace pash::sdk
