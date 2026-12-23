/**
 * @file UnlockChain.h
 * @brief Where the master password comes from, and how a vault is opened with it (ARCHITECTURE.md §5.4).
 */

#pragma once

#include "platform/Platform.h"

#include <pash/algo/SecureString.h>
#include <pash/core/FileLock.h>
#include <pash/core/VaultStore.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console
{
class Console;
} // namespace pash::console

namespace pash::shell
{

/**
 * @brief Why a password is needed.
 */
enum class PasswordPurpose : std::uint8_t
{
    Unlock,      ///< Open a locked vault.
    Reauth,      ///< Prove it is the user again (CommandFlag::Reauth): always checked against the file.
    NewPassword, ///< Set a master password (`profile create`, `profile passwd`).
    Copy,        ///< Open a copy of the vault saved under another password setting, such as a version of it in git.
};

struct PasswordRequest
{
    PasswordRequest(std::string_view profile, PasswordPurpose purpose = PasswordPurpose::Unlock, int attempt = 1,
                    std::string_view origin = {}) noexcept
        : profile(profile), purpose(purpose), attempt(attempt), origin(origin)
    {
    }

    std::string_view profile;
    PasswordPurpose purpose = PasswordPurpose::Unlock;
    int attempt = 1;         ///< 1 for the first try at this source.
    std::string_view origin; ///< For a copy: where it comes from, such as "origin/main".
};

/**
 * @brief One place a password can come from.
 */
class PasswordSource
{
public:
    virtual ~PasswordSource() = default;

    /**
     * @brief For messages, e.g. "standard input".
     */
    virtual std::string Describe() const = 0;

    /**
     * @brief Given on the command line (`--password-stdin`, `--password-fd`): then it is the only source, and a
     * missing or wrong password fails at once instead of falling back to a prompt.
     */
    virtual bool Explicit() const noexcept
    {
        return false;
    }

    /**
     * @brief How often a wrong password may be retried from here.
     */
    virtual int Attempts() const noexcept
    {
        return 1;
    }

    virtual bool Supports(PasswordPurpose purpose) const noexcept = 0;

    /**
     * @brief The password, or nothing if this source has none (no terminal, the command failed, the input ended).
     * @throws console::InterruptedError If the user cancelled a prompt.
     */
    virtual std::optional<algo::SecureString> Take(const PasswordRequest& request) = 0;
};

/**
 * @brief `--password-stdin` (fd 0) and `--password-fd N`: one line per password, read unbuffered.
 * @details A command that needs two passwords (`profile passwd`: the current one, then the new one) reads two lines.
 */
class FdPasswordSource final : public PasswordSource
{
public:
    explicit FdPasswordSource(int fd) noexcept;

    std::string Describe() const override;
    bool Explicit() const noexcept override;
    bool Supports(PasswordPurpose purpose) const noexcept override;
    std::optional<algo::SecureString> Take(const PasswordRequest& request) override;

private:
    int _fd;
};

using platform::Spawner;

/**
 * @brief `password-command` in .pash.conf: its standard output, without the final line break, is the password.
 * @details Split into words like a REPL line (no `$N`) and run directly, never through a shell, with PASH_PROFILE
 * set to the profile, so one command can serve several profiles. Not used for new passwords. Failures are warnings:
 * the chain moves on to the next source.
 */
class CommandPasswordSource final : public PasswordSource
{
public:
    CommandPasswordSource(std::string commandLine, console::Console& console, Spawner spawn);

    std::string Describe() const override;
    bool Supports(PasswordPurpose purpose) const noexcept override;
    std::optional<algo::SecureString> Take(const PasswordRequest& request) override;

private:
    void Warn(const std::string& message) const;

    std::string _commandLine;
    console::Console& _console;
    Spawner _spawn;
};

/**
 * @brief A hidden prompt on the controlling terminal, up to three tries. New passwords are asked twice.
 */
class TerminalPasswordSource final : public PasswordSource
{
public:
    explicit TerminalPasswordSource(console::Console& console) noexcept;

    std::string Describe() const override;
    int Attempts() const noexcept override;
    bool Supports(PasswordPurpose purpose) const noexcept override;
    std::optional<algo::SecureString> Take(const PasswordRequest& request) override;

private:
    console::Console& _console;
};

/**
 * @brief A vault opened under its lock.
 */
struct OpenedVault
{
    core::FileLock lock;
    core::UnlockedVault vault;
};

/**
 * @brief A copy of a vault opened with a password (UnlockChain::OpenCopy()).
 */
struct OpenedCopy
{
    core::UnlockedVault copy;     ///< with its own key, for further copies saved with the same one
    bool currentPassword = false; ///< whether its password is also the current vault's
};

/**
 * @brief The ordered password sources, and the one way vaults get opened.
 * @details No lock is held while a source waits for the user: the password comes first, then the lock, then
 * core::VaultStore::Open(). A wrong password releases the lock before asking again.
 */
class UnlockChain
{
public:
    static constexpr std::size_t kMinPasswordLength = 8; ///< In code points.

    UnlockChain(console::Console& console, std::chrono::milliseconds lockTimeout) noexcept;

    /**
     * @brief Append a source; earlier sources win.
     */
    void Add(std::unique_ptr<PasswordSource> source);

    std::chrono::milliseconds LockTimeout() const noexcept;

    /**
     * @brief Open a vault with the first password that works.
     * @throws core::NotFound If there is no vault (checked before anyone is asked). core::AuthError If the password
     * was wrong. sdk::Error With ExitCode::NeedsInteraction if no source has a password. core::BusyError If the lock
     * is held elsewhere. console::InterruptedError
     */
    OpenedVault Open(const core::VaultStore& store, core::LockMode mode, std::string_view profile,
                     PasswordPurpose purpose);

    /**
     * @brief A new master password: one line from an explicit source, or asked twice on the terminal.
     * @throws sdk::Error If it is too short, or no source has one. console::Error If the entries never matched.
     */
    algo::SecureString NewPassword(std::string_view profile);

    /**
     * @brief Open a copy of a vault held in memory, such as a version of it in git, with the master password it was
     * saved with: for a copy that the current vault's key does not open (core::UnlockedVault::OpenCopy() first).
     * @details Asked as "Master password of 'alice' on origin/main". Unlike Open(), this is asked while the caller
     * holds the vault's lock: the copy is not a file anyone else uses, and the command needs the lock throughout.
     * @param file The bytes of the vault copy.
     * @param profile The profile the copy belongs to, for the prompt.
     * @param origin How messages name the copy, such as "origin/main".
     * @param current The vault it is a copy of, to tell whether the password is also its own.
     * @throws core::FormatError If it is not a vault. core::AuthError If the password was wrong. sdk::Error With
     * ExitCode::NeedsInteraction if no source has a password. console::InterruptedError
     */
    OpenedCopy OpenCopy(std::span<const std::byte> file, std::string_view profile, std::string_view origin,
                        const core::UnlockedVault& current);

private:
    std::vector<PasswordSource*> Candidates(PasswordPurpose purpose) const;

    console::Console& _console;
    std::chrono::milliseconds _lockTimeout;
    std::vector<std::unique_ptr<PasswordSource>> _sources;
};

} // namespace pash::shell
