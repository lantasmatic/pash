/**
 * @file ShellTest.h
 * @brief Fixtures shared by the shell suite: a temporary data home with profiles, and scripted password sources.
 */

#pragma once

#include "core/TempDir.h"

#include "Paths.h"
#include "ProfileStore.h"
#include "UnlockChain.h"

#include <pash/algo/Kdf.h>
#include <pash/algo/SecureString.h>
#include <pash/core/FileLock.h>
#include <pash/core/VaultPath.h>
#include <pash/core/VaultStore.h>

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pash::shell::test
{

/// Fast enough for unit tests; real vaults use algo's defaults.
inline constexpr algo::KdfParams kTinyKdf{ .memoryKiB = 8, .passes = 1, .lanes = 1 };

/// Short, so that contention tests fail fast.
inline constexpr std::chrono::milliseconds kShortLockTimeout{ 50 };

/**
 * @brief A temporary data home with a ProfileStore on its vault/ directory.
 */
struct TestHome
{
    tests::TempDir dir;
    ProfileStore profiles{ VaultRoot(dir.Path()) };

    /**
     * @brief Create a profile with a vault, and optionally fill it.
     */
    void CreateProfile(std::string_view name, std::string_view password,
                       const std::function<void(core::Vault&)>& fill = {}) const
    {
        profiles.CreateDirectory(name);
        const core::VaultStore store = profiles.StoreFor(name);
        const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
        core::UnlockedVault vault = store.Create(lock, algo::SecureString(password), kTinyKdf);
        if (fill)
        {
            fill(vault.GetVault());
            (void)store.Save(lock, vault);
        }
    }

    /**
     * @brief Change a profile's vault from "another process": open, edit and save with its own store and lock.
     */
    void EditElsewhere(std::string_view name, std::string_view password,
                       const std::function<void(core::Vault&)>& edit) const
    {
        const core::VaultStore store = profiles.StoreFor(name);
        const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString(password));
        edit(vault.GetVault());
        (void)store.Save(lock, vault);
    }
};

/**
 * @brief A password source that hands out scripted passwords and records what it was asked.
 */
class ScriptedSource final : public PasswordSource
{
public:
    explicit ScriptedSource(std::vector<std::string> passwords, bool isExplicit = false, int attempts = 1)
        : _passwords(passwords.begin(), passwords.end()), _explicit(isExplicit), _attempts(attempts)
    {
    }

    std::vector<PasswordRequest> requests;              ///< Profile views are only valid during Take().
    std::vector<std::string> profiles;                  ///< The profile of each request, copied.
    std::function<void(const PasswordRequest&)> onTake; ///< Runs inside Take(), e.g. to probe the lock.
    bool supportsNew = true;

    std::string Describe() const override
    {
        return "the script";
    }

    bool Explicit() const noexcept override
    {
        return _explicit;
    }

    int Attempts() const noexcept override
    {
        return _attempts;
    }

    bool Supports(PasswordPurpose purpose) const noexcept override
    {
        return supportsNew || purpose != PasswordPurpose::NewPassword;
    }

    std::optional<algo::SecureString> Take(const PasswordRequest& request) override
    {
        requests.push_back(request);
        profiles.emplace_back(request.profile);
        if (onTake)
        {
            onTake(request);
        }
        if (_passwords.empty())
        {
            return std::nullopt;
        }
        algo::SecureString password(_passwords.front());
        _passwords.pop_front();
        return password;
    }

    std::size_t Remaining() const noexcept
    {
        return _passwords.size();
    }

private:
    std::deque<std::string> _passwords;
    bool _explicit;
    int _attempts;
};

/**
 * @brief Add a scripted source to a chain and keep a pointer to it.
 */
inline ScriptedSource& AddScripted(UnlockChain& chain, std::vector<std::string> passwords, bool isExplicit = false,
                                   int attempts = 1)
{
    auto source = std::make_unique<ScriptedSource>(std::move(passwords), isExplicit, attempts);
    ScriptedSource& raw = *source;
    chain.Add(std::move(source));
    return raw;
}

inline core::VaultPath P(std::string_view text)
{
    return core::VaultPath::Parse(text);
}

} // namespace pash::shell::test
