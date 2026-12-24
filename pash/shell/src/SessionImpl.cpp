#include "SessionImpl.h"

#include <pash/algo/Wipe.h>
#include <pash/core/Node.h>
#include <pash/core/Vault.h>
#include <pash/sdk/Error.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace pash::shell
{

namespace
{

std::string Quote(std::string_view name)
{
    return "'" + std::string(name) + "'";
}

bool NonEmpty(const std::optional<std::string>& value)
{
    return value && !value->empty();
}

/**
 * @brief Move a path up to its nearest ancestor that is a group in the vault.
 * @return Whether it moved.
 */
bool ClampToGroup(const core::Vault& vault, core::VaultPath& path)
{
    core::VaultPath candidate = path;
    while (!candidate.IsRoot())
    {
        const core::Node* node = vault.Find(candidate);
        if (node && node->AsGroup())
        {
            break;
        }
        candidate = candidate.Parent();
    }
    const bool moved = candidate != path;
    path = std::move(candidate);
    return moved;
}

} // namespace

SessionImpl::SessionImpl(const ProfileStore& profiles, UnlockChain& unlock, SessionSettings settings)
    : _profiles(profiles), _unlock(unlock), _settings(std::move(settings))
{
}

SessionImpl::~SessionImpl()
{
    Lock();
    ClearVariables();
}

// ---------- sdk::Session

bool SessionImpl::IsInteractive() const
{
    return _interactive;
}

const core::VaultPath& SessionImpl::Cwd() const
{
    return _cwd;
}

const core::VaultPath& SessionImpl::PreviousCwd() const
{
    return _previous;
}

void SessionImpl::SetCwd(const core::VaultPath& path)
{
    _previous = std::exchange(_cwd, path);
}

core::VaultPath SessionImpl::Resolve(std::string_view userPath) const
{
    return core::VaultPath::Parse(userPath, _cwd);
}

std::optional<core::VaultPath> SessionImpl::Scope() const
{
    return _scope;
}

void SessionImpl::SetPathResults(std::vector<core::VaultPath> results)
{
    // Only the slots the new list fills: a short list leaves the rest of a longer one.
    for (std::size_t i = 0; i < std::min(results.size(), _results.size()); ++i)
    {
        _results[i].value.Clear();
        _results[i].kind = ResultSlot::Kind::Path;
        _results[i].path = std::move(results[i]);
    }
}

void SessionImpl::RequestLock()
{
    _lockRequested = true;
}

bool SessionImpl::TakeLockRequest() noexcept
{
    return std::exchange(_lockRequested, false);
}

void SessionImpl::SetValueResults(std::span<const std::string_view> values)
{
    for (std::size_t i = 0; i < std::min(values.size(), _results.size()); ++i)
    {
        SetValueResult(i, values[i]);
    }
}

void SessionImpl::SetValueResult(std::size_t index, std::optional<std::string_view> value)
{
    ResultSlot& slot = _results.at(index);
    slot.value.Clear();
    slot.path = {};
    slot.kind = ResultSlot::Kind::Empty;
    if (value)
    {
        slot.value.Append(*value);
        slot.kind = ResultSlot::Kind::Value;
    }
}

// ---------- host side

void SessionImpl::SetInteractive(bool interactive) noexcept
{
    _interactive = interactive;
}

void SessionImpl::SetScope(std::optional<core::VaultPath> scope)
{
    _scope = std::move(scope);
}

std::optional<std::string> SessionImpl::Result(std::size_t n) const
{
    if (const auto path = ResultPath(n))
    {
        return path->ToString();
    }
    if (const algo::SecureString* value = ResultValue(n))
    {
        return std::string(value->View());
    }
    return std::nullopt;
}

std::optional<core::VaultPath> SessionImpl::ResultPath(std::size_t n) const
{
    if (n < _results.size() && _results[n].kind == ResultSlot::Kind::Path)
    {
        return _results[n].path;
    }
    return std::nullopt;
}

const algo::SecureString* SessionImpl::ResultValue(std::size_t n) const noexcept
{
    return n < _results.size() && _results[n].kind == ResultSlot::Kind::Value ? &_results[n].value : nullptr;
}

bool SessionImpl::ResultGone(std::size_t n) const noexcept
{
    return n < _results.size() && _results[n].kind == ResultSlot::Kind::Gone;
}

void SessionImpl::ClearResults() noexcept
{
    for (ResultSlot& slot : _results)
    {
        slot.value.Clear();
        slot.kind = ResultSlot::Kind::Empty;
        slot.path = {};
    }
}

Expansions SessionImpl::LineExpansions(bool values) const
{
    return { [this, values](std::size_t n) -> std::optional<std::string> {
                if (ResultGone(n))
                {
                    throw sdk::Error(sdk::ExitCode::Usage, "result $" + std::to_string(n) + " is gone",
                                     "it was removed or moved since; run 'ls' or 'find' again");
                }
                if (const auto path = ResultPath(n))
                {
                    return path->ToString();
                }
                const algo::SecureString* value = values ? ResultValue(n) : nullptr;
                return value ? std::optional<std::string>(value->View()) : std::nullopt;
            },
             [this](std::string_view name) { return Variable(name); } };
}

const std::optional<std::string>& SessionImpl::CurrentProfile() const noexcept
{
    return _current;
}

void SessionImpl::UseProfile(std::string_view name)
{
    const ProfileEntry profile = RequireProfile(name);
    if (_vaultProfile != profile.name)
    {
        Reset();
    }
    _current = profile.name;
}

std::string SessionImpl::ResolveProfile() const
{
    if (_interactive && _current)
    {
        // Chosen at start-up or with `profile use`: that choice beats -u and PASH_USER from then on.
        return *_current;
    }
    if (auto requested = RequestedProfile())
    {
        return std::move(*requested);
    }

    std::vector<ProfileEntry> profiles = _profiles.List();
    std::erase_if(profiles, [](const ProfileEntry& entry) { return entry.state == ProfileState::Legacy; });
    if (profiles.size() == 1)
    {
        return profiles.front().name;
    }
    if (profiles.empty())
    {
        throw sdk::Error(sdk::ExitCode::Error, "no profile found", "create one with 'pash profile create <name>'");
    }
    throw sdk::Error(sdk::ExitCode::Error, "which profile? There are several: " + _profiles.NameList(),
                     "pass -u NAME, set PASH_USER, or set default-profile in the configuration file");
}

std::optional<std::string> SessionImpl::RequestedProfile() const
{
    for (const std::optional<std::string>* name :
         { &_settings.user, &_settings.userVariable, &_settings.defaultProfile })
    {
        if (NonEmpty(*name))
        {
            return *name;
        }
    }
    return std::nullopt;
}

ProfileEntry SessionImpl::RequireProfile(std::string_view name) const
{
    ProfileStore::ValidateName(name);
    std::optional<ProfileEntry> profile = _profiles.Find(name);
    if (!profile)
    {
        std::string hint;
        if (const auto similar = _profiles.FindIgnoringCase(name))
        {
            hint = "did you mean " + Quote(similar->name) + "?";
        }
        else if (const std::string names = _profiles.NameList(); !names.empty())
        {
            hint = "profiles: " + names;
        }
        else
        {
            hint = "create it with 'pash profile create " + std::string(name) + "'";
        }
        throw sdk::Error(sdk::ExitCode::Error, "no profile named " + Quote(name), hint);
    }
    if (profile->state == ProfileState::Legacy)
    {
        throw sdk::Error(sdk::ExitCode::Error, Quote(name) + " holds a PassBashPro profile, which pash cannot open",
                         "dump it with PassBashPro's 'order 66', then run 'pash import-legacy FILE'");
    }
    return std::move(*profile);
}

Grant SessionImpl::Ensure(sdk::Access need, std::uint32_t flags)
{
    Grant grant;
    grant.access = need;
    if (need == sdk::Access::None)
    {
        return grant;
    }

    const ProfileEntry profile = RequireProfile(ResolveProfile());
    if (_vaultProfile && *_vaultProfile != profile.name)
    {
        Reset(); // another profile's vault, group and results mean nothing here
    }

    core::VaultStore store = _profiles.StoreFor(profile.name);
    grant.profile = sdk::ProfileInfo{ profile.name, store.Directory(), store.DatabaseFile() };
    grant.store = store;

    const bool exclusive = need == sdk::Access::Write || (flags & sdk::CommandFlag::ModifiesFiles) != 0;
    const core::LockMode mode = exclusive ? core::LockMode::Exclusive : core::LockMode::Shared;

    if (need == sdk::Access::Profile)
    {
        grant.lock = store.Lock(mode, _unlock.LockTimeout());
        return grant;
    }

    const bool reauth = (flags & sdk::CommandFlag::Reauth) != 0;
    if (_vault && !reauth)
    {
        grant.lock = store.Lock(mode, _unlock.LockTimeout());
        switch (store.Refresh(grant.lock, *_vault))
        {
        case core::RefreshResult::Unchanged:
            break;
        case core::RefreshResult::Reloaded:
            grant.reloaded = true;
            Revalidate(grant);
            break;
        case core::RefreshResult::NeedsPassword:
            // The password changed elsewhere: ask again, without holding the lock while asking.
            grant.lock.Release();
            _vault.reset();
            _vaultProfile.reset();
            break;
        }
        if (_vault)
        {
            grant.vault = &*_vault;
            return grant;
        }
    }

    OpenedVault opened =
        _unlock.Open(store, mode, profile.name, reauth ? PasswordPurpose::Reauth : PasswordPurpose::Unlock);
    grant.lock = std::move(opened.lock);
    _vault.reset();
    _vault.emplace(std::move(opened.vault));
    _vaultProfile = profile.name;
    Revalidate(grant); // after auto-lock or a reauth the vault may have changed under the current group
    grant.vault = &*_vault;
    return grant;
}

void SessionImpl::Revalidate(Grant& grant)
{
    grant.cwdMoved = RevalidatePaths() || grant.cwdMoved;
}

bool SessionImpl::RevalidatePaths()
{
    if (!_vault)
    {
        return false;
    }
    const core::Vault& vault = _vault->GetVault();
    const bool moved = ClampToGroup(vault, _cwd);
    ClampToGroup(vault, _previous);
    // A gone result leaves a gap: renumbering would make `rm $3` remove what used to be `$4`.
    for (ResultSlot& slot : _results)
    {
        if (slot.kind == ResultSlot::Kind::Path && vault.Find(slot.path) == nullptr)
        {
            slot.kind = ResultSlot::Kind::Gone;
        }
    }
    return moved;
}

void SessionImpl::SetVariable(std::string_view name, std::string value)
{
    const auto it = _variables.find(name);
    if (it == _variables.end())
    {
        _variables.emplace(std::string(name), std::move(value));
        return;
    }
    algo::SecureWipe(it->second.data(), it->second.size());
    it->second = std::move(value);
}

bool SessionImpl::UnsetVariable(std::string_view name) noexcept
{
    const auto it = _variables.find(name);
    if (it == _variables.end())
    {
        return false;
    }
    algo::SecureWipe(it->second.data(), it->second.size());
    _variables.erase(it);
    return true;
}

std::optional<std::string> SessionImpl::Variable(std::string_view name) const
{
    const auto it = _variables.find(name);
    return it == _variables.end() ? std::nullopt : std::optional(it->second);
}

const std::map<std::string, std::string, std::less<>>& SessionImpl::Variables() const noexcept
{
    return _variables;
}

void SessionImpl::ClearVariables() noexcept
{
    for (auto& [name, value] : _variables)
    {
        algo::SecureWipe(value.data(), value.size());
    }
    _variables.clear();
}

bool SessionImpl::IsUnlocked() const noexcept
{
    return _vault.has_value();
}

const core::Vault* SessionImpl::VaultView() const noexcept
{
    return _vault ? &_vault->GetVault() : nullptr;
}

void SessionImpl::Lock() noexcept
{
    _vault.reset(); // destroying the UnlockedVault wipes the key, and the entries wipe their values
    _vaultProfile.reset();
    ClearResults();
}

void SessionImpl::Reset() noexcept
{
    Lock();
    _cwd = {};
    _previous = {};
    _scope.reset();
}

void SessionImpl::ForgetProfile(std::string_view name) noexcept
{
    if (_vaultProfile == name || _current == name)
    {
        Reset();
    }
    if (_current == name)
    {
        _current.reset();
    }
}

void SessionImpl::RenameProfile(std::string_view from, std::string_view to)
{
    if (_vaultProfile == from)
    {
        _vaultProfile = std::string(to);
    }
    if (_current == from)
    {
        _current = std::string(to);
    }
}

void SessionImpl::AdoptVault(std::string_view profile, core::UnlockedVault vault)
{
    if (_vaultProfile && *_vaultProfile != profile)
    {
        return;
    }
    if (_current && *_current != profile)
    {
        return;
    }
    _vault.reset();
    _vault.emplace(std::move(vault));
    _vaultProfile = std::string(profile);
    RevalidatePaths();
}

} // namespace pash::shell
