/**
 * @file SessionImpl.h
 * @brief The shell's session: current profile, unlocked vault, current group, scope and `$N` (ARCHITECTURE.md §5.3).
 */

#pragma once

#include "ProfileStore.h"
#include "Tokenizer.h"
#include "UnlockChain.h"

#include <pash/algo/SecureString.h>
#include <pash/core/FileLock.h>
#include <pash/core/VaultPath.h>
#include <pash/core/VaultStore.h>
#include <pash/sdk/Access.h>
#include <pash/sdk/Profile.h>
#include <pash/sdk/Session.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief Where the profile comes from when the REPL has not chosen one (ARCHITECTURE.md §5.3, step 4).
 */
struct SessionSettings
{
    std::optional<std::string> user;           ///< -u, --user
    std::optional<std::string> userVariable;   ///< PASH_USER
    std::optional<std::string> defaultProfile; ///< default-profile in .pash.conf
};

/**
 * @brief What Session::Ensure() resolved for one dispatch. Holds the lock until destroyed or released.
 */
struct Grant
{
    sdk::Access access = sdk::Access::None;
    std::optional<sdk::ProfileInfo> profile; ///< From Access::Profile up.
    std::optional<core::VaultStore> store;   ///< From Access::Profile up.
    core::FileLock lock;                     ///< From Access::Profile up, until released.
    core::UnlockedVault* vault = nullptr;    ///< From Access::Read up. Owned by the session.
    bool reloaded = false;                   ///< Another process saved; the vault was read again.
    bool cwdMoved = false;                   ///< The current group was gone after a reload; it moved up.

    void ReleaseLock() noexcept
    {
        lock.Release();
    }
};

class SessionImpl final : public sdk::Session
{
public:
    SessionImpl(const ProfileStore& profiles, UnlockChain& unlock, SessionSettings settings);
    ~SessionImpl() override;

    /// Where passwords come from, for a copy of the vault (ContextImpl::OpenVaultCopy()).
    UnlockChain& Unlock() noexcept
    {
        return _unlock;
    }

    SessionImpl(const SessionImpl&) = delete;
    SessionImpl& operator=(const SessionImpl&) = delete;

    // ---------- sdk::Session

    bool IsInteractive() const override;
    const core::VaultPath& Cwd() const override;
    const core::VaultPath& PreviousCwd() const override;
    void SetCwd(const core::VaultPath& path) override;
    core::VaultPath Resolve(std::string_view userPath) const override;
    std::optional<core::VaultPath> Scope() const override;
    void SetPathResults(std::vector<core::VaultPath> results) override;
    void SetValueResults(std::span<const std::string_view> values) override;
    void SetValueResult(std::size_t index, std::optional<std::string_view> value) override;
    void RequestLock() override;

    // ---------- the host's side

    /**
     * @brief Whether a command asked for the vault to be locked when it ends (RequestLock()); asking again resets it.
     */
    bool TakeLockRequest() noexcept;

    void SetInteractive(bool interactive) noexcept;

    void SetScope(std::optional<core::VaultPath> scope);

    /**
     * @brief `$n` (0 to 9) as text: a path, or a value. Nothing if it is empty or gone (ResultGone()).
     */
    std::optional<std::string> Result(std::size_t n) const;

    /**
     * @brief `$n` if it is a path.
     */
    std::optional<core::VaultPath> ResultPath(std::size_t n) const;

    /**
     * @brief `$n` if it is a value, such as a password from `generate`; null otherwise.
     */
    const algo::SecureString* ResultValue(std::size_t n) const noexcept;

    /**
     * @brief Whether `$n` was a path whose node was removed or moved since. The numbers of the others stay.
     */
    bool ResultGone(std::size_t n) const noexcept;

    /**
     * @brief Wipe and forget every result (`flush`).
     */
    void ClearResults() noexcept;

    /**
     * @brief `$N` and `$NAME` for the tokenizer. Using a gone result is a usage error that says so.
     * @param values Whether `$N` may expand to a value. The completer leaves values out: it has no use for a password.
     */
    Expansions LineExpansions(bool values = true) const;

    /**
     * @brief The profile the interactive shell is on, once chosen.
     */
    const std::optional<std::string>& CurrentProfile() const noexcept;

    /**
     * @brief Switch the interactive shell to a profile. Locks the vault of the previous one, and starts again at the
     * root with no results. The new profile is unlocked when a command first needs it.
     * @throws sdk::Error If there is no such profile, or pash cannot open it.
     */
    void UseProfile(std::string_view name);

    /**
     * @brief The profile a command runs on: the interactive shell's current one, then -u, PASH_USER,
     * default-profile and finally the only profile there is.
     * @throws sdk::Error If none applies (no profile, or several and no choice).
     */
    std::string ResolveProfile() const;

    /**
     * @brief The profile asked for by name, without looking at the profiles there are: -u, then PASH_USER, then
     * default-profile, as ResolveProfile() takes them.
     */
    std::optional<std::string> RequestedProfile() const;

    /**
     * @brief The profile of this name, if pash can use it.
     * @throws sdk::Error With hints, if it does not exist or is a PassBashPro profile. core::InvalidName
     */
    ProfileEntry RequireProfile(std::string_view name) const;

    /**
     * @brief Resolve the profile, lock it and unlock it as `need` and `flags` require (ARCHITECTURE.md §5.3).
     * @details Shared lock for Profile and Read, exclusive for Write and CommandFlag::ModifiesFiles. A vault already
     * unlocked is refreshed under the lock; CommandFlag::Reauth always opens it from disk with a fresh password.
     */
    Grant Ensure(sdk::Access need, std::uint32_t flags);

    bool IsUnlocked() const noexcept;

    /**
     * @brief The unlocked vault, for completion; null while locked.
     */
    const core::Vault* VaultView() const noexcept;

    /**
     * @brief Wipe the key, the decrypted vault and `$N` (`lock`, auto-lock, exit). The current group and the
     * variables are kept.
     */
    void Lock() noexcept;

    /**
     * @brief After the vault changed: move the current and previous groups up to groups that exist, and mark results
     * whose nodes are gone. The dispatcher calls it after every save; Ensure() after every reload.
     * @return Whether the current group moved.
     */
    bool RevalidatePaths();

    // ---------- shell variables (`set`, `unset`, `$NAME`): the interactive shell's own, never given to programs

    /**
     * @brief Set a variable. The caller checks the name (IsVariableName()). An old value is wiped.
     */
    void SetVariable(std::string_view name, std::string value);

    /**
     * @return False if it was not set.
     */
    bool UnsetVariable(std::string_view name) noexcept;

    std::optional<std::string> Variable(std::string_view name) const;

    /**
     * @brief Every variable, sorted by name.
     */
    const std::map<std::string, std::string, std::less<>>& Variables() const noexcept;

    /**
     * @brief Wipe and forget every variable: when the interactive shell ends.
     */
    void ClearVariables() noexcept;

    /**
     * @brief A profile was deleted: forget everything about it.
     */
    void ForgetProfile(std::string_view name) noexcept;

    /**
     * @brief A profile was renamed: follow it.
     */
    void RenameProfile(std::string_view from, std::string_view to);

    /**
     * @brief Keep a vault a built-in opened itself (`profile passwd`, which re-encrypts it under a new key), so the
     * next command does not ask again. Ignored unless the session is on that profile or holds no vault.
     */
    void AdoptVault(std::string_view profile, core::UnlockedVault vault);

private:
    void Revalidate(Grant& grant);

    void Reset() noexcept;

    const ProfileStore& _profiles;
    UnlockChain& _unlock;
    SessionSettings _settings;
    bool _interactive = false;
    bool _lockRequested = false;
    std::optional<std::string> _current;      ///< The interactive shell's profile.
    std::optional<std::string> _vaultProfile; ///< Whose vault _vault holds.
    std::optional<core::UnlockedVault> _vault;
    core::VaultPath _cwd;
    core::VaultPath _previous;
    std::optional<core::VaultPath> _scope;

    /**
     * @brief One of the results `$0`..`$9`.
     */
    struct ResultSlot
    {
        enum class Kind : std::uint8_t
        {
            Empty,
            Path,
            Gone, ///< a path whose node was removed or moved
            Value,
        };

        Kind kind = Kind::Empty;
        core::VaultPath path;
        algo::SecureString value;
    };

    std::array<ResultSlot, sdk::kResultCount> _results;
    std::map<std::string, std::string, std::less<>> _variables;
};

} // namespace pash::shell
