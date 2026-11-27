#include "ContextImpl.h"

#include "Shell.h"

#include <pash/console/Prompts.h>
#include <pash/sdk/Error.h>

#include <optional>
#include <stdexcept>
#include <utility>

namespace pash::shell
{

ContextImpl::ContextImpl(console::Console& console, SessionImpl& session, ServicesImpl& services, Grant& grant,
                         bool assumeYes, DispatchMode mode, Shell* shell) noexcept
    : _console(console), _session(session), _services(services), _grant(grant), _assumeYes(assumeYes), _mode(mode),
      _shell(shell), _scopedServices(*this)
{
}

ContextImpl::~ContextImpl() = default;

sdk::Access ContextImpl::Granted() const
{
    return _grant.access;
}

console::Console& ContextImpl::GetConsole()
{
    return _console;
}

sdk::Session& ContextImpl::GetSession()
{
    return _session;
}

sdk::Services& ContextImpl::GetServices()
{
    return _scopedServices;
}

void ContextImpl::Need(sdk::Access level) const
{
    if (_grant.access < level)
    {
        throw sdk::AccessDenied(_grant.access, level);
    }
}

core::UnlockedVault& ContextImpl::Unlocked() const
{
    if (_nested)
    {
        throw std::logic_error("the vault cannot be used after RunNested(): it may have been reloaded");
    }
    if (!_grant.vault)
    {
        throw std::logic_error("the vault was granted but is not unlocked");
    }
    return *_grant.vault;
}

const sdk::ProfileInfo& ContextImpl::GetProfile()
{
    Need(sdk::Access::Profile);
    return *_grant.profile;
}

const core::Vault& ContextImpl::GetVault()
{
    Need(sdk::Access::Read);
    return Unlocked().GetVault();
}

core::Vault& ContextImpl::EditVault()
{
    Need(sdk::Access::Write);
    if (_saved)
    {
        throw std::logic_error(
            "EditVault() cannot be called once the vault is saved: AfterSave() actions only read it");
    }
    return Unlocked().GetVault();
}

sdk::VaultCopy ContextImpl::OpenVaultCopy(std::span<const std::byte> file, std::string_view origin)
{
    Need(sdk::Access::Read);
    const core::UnlockedVault& current = Unlocked();
    const core::VaultHeader header = core::ReadVaultHeader(file);
    if (std::optional<core::Vault> vault = current.OpenCopy(file))
    {
        return { std::move(*vault), header, true };
    }
    for (const OpenedCopy& opened : _copies)
    {
        if (std::optional<core::Vault> vault = opened.copy.OpenCopy(file))
        {
            return { std::move(*vault), header, opened.currentPassword };
        }
    }
    OpenedCopy opened = _session.Unlock().OpenCopy(file, _grant.profile->name, origin, current);
    sdk::VaultCopy copy{ opened.copy.GetVault(), header, opened.currentPassword };
    _copies.push_back(std::move(opened));
    return copy;
}

void ContextImpl::AfterSave(std::function<void()> action)
{
    Need(sdk::Access::Write);
    if (_saved)
    {
        throw std::logic_error("AfterSave() cannot be called once the vault is saved");
    }
    _afterSave.push_back(std::move(action));
}

void ContextImpl::RunAfterSave()
{
    _saved = true;
    std::vector<std::function<void()>> actions = std::move(_afterSave);
    _afterSave.clear();
    for (const std::function<void()>& action : actions)
    {
        action();
    }
}

bool ContextImpl::Confirm(std::string_view question)
{
    if (_assumeYes)
    {
        return true;
    }
    if (!_console.GetTerminal())
    {
        throw sdk::Error(sdk::ExitCode::NeedsInteraction, "needs a confirmation, and there is no terminal to ask",
                         "pass --yes to confirm");
    }
    return console::Confirm(_console, question, false);
}

std::optional<std::string> ContextImpl::Setting(std::string_view key) const
{
    if (!_shell || key.find('.') == std::string_view::npos)
    {
        return std::nullopt; // pash's own settings are not for plugins
    }
    const auto& values = _shell->Settings().values;
    const auto found = values.find(key);
    return found == values.end() ? std::nullopt : std::optional<std::string>(found->second);
}

std::optional<std::chrono::milliseconds> ContextImpl::IdleTimeout() const
{
    if (!_shell || _shell->Settings().autoLock.count() == 0)
    {
        return std::nullopt;
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(_shell->Settings().autoLock);
}

Shell& ContextImpl::GetShell() const
{
    if (!_shell)
    {
        throw std::logic_error("this command needs the shell");
    }
    return *_shell;
}

SessionImpl& ContextImpl::GetSessionImpl() noexcept
{
    return _session;
}

Grant& ContextImpl::GetGrant() noexcept
{
    return _grant;
}

bool ContextImpl::AssumeYes() const noexcept
{
    return _assumeYes;
}

DispatchMode ContextImpl::Mode() const noexcept
{
    return _mode;
}

ContextImpl& ContextImpl::From(sdk::Context& context) noexcept
{
    return static_cast<ContextImpl&>(context);
}

// ---------- ScopedServices

ContextImpl::ScopedServices::ScopedServices(ContextImpl& context) noexcept : _context(context)
{
}

ContextImpl::ScopedServices::~ScopedServices() = default;

sdk::Clipboard& ContextImpl::ScopedServices::GetClipboard()
{
    return _context._services.GetClipboard();
}

sdk::ExitCode ContextImpl::ScopedServices::RunNested(const sdk::NestedShellSpec& spec)
{
    if (_context._grant.access == sdk::Access::Write)
    {
        // The transaction around this command would span every nested save.
        throw std::logic_error("RunNested() cannot be called by a command with write access");
    }
    // Each nested line takes its own lock; holding this one would block every nested write (ARCHITECTURE.md §5.7).
    _context._grant.ReleaseLock();
    _context._nested = true;
    return _context._services.RunNested(spec);
}

bool ContextImpl::ScopedServices::ReadInputLine(console::SecretSink& out)
{
    return _context._services.ReadInputLine(out);
}

void ContextImpl::ScopedServices::ReadInput(console::SecretSink& out, std::size_t limit)
{
    _context._services.ReadInput(out, limit);
}

std::unique_ptr<sdk::ProfileDraft> ContextImpl::ScopedServices::DraftProfile(std::string_view name)
{
    return _context._services.DraftProfile(name);
}

std::string ContextImpl::ScopedServices::DeviceName()
{
    return _context._services.DeviceName();
}

std::optional<std::filesystem::path> ContextImpl::ScopedServices::FindProgram(std::string_view name)
{
    return _context._services.FindProgram(name);
}

sdk::ProcessResult ContextImpl::ScopedServices::RunProcess(const sdk::ProcessSpec& spec)
{
    // What the command printed so far comes before what the program prints to the same terminal.
    _context._console.Flush();
    return _context._services.RunProcess(spec);
}

} // namespace pash::shell
