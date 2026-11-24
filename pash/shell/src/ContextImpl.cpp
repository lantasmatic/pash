#include "ContextImpl.h"

#include <pash/sdk/Error.h>

namespace pash::shell
{

ContextImpl::ContextImpl(Shell& shell, console::Console& console, sdk::Access granted) noexcept
    : _shell(shell), _console(console), _granted(granted)
{
}

ContextImpl::~ContextImpl() = default;

sdk::Access ContextImpl::Granted() const
{
    return _granted;
}

console::Console& ContextImpl::GetConsole()
{
    return _console;
}

// Sessions, services, profiles and the vault arrive with the session model (roadmap phase 3, milestones 2 and 3).
// Until then only Access::None is ever granted.

sdk::Session& ContextImpl::GetSession()
{
    throw sdk::Error(sdk::ExitCode::Error, "sessions are not available yet");
}

sdk::Services& ContextImpl::GetServices()
{
    throw sdk::Error(sdk::ExitCode::Error, "services are not available yet");
}

const sdk::ProfileInfo& ContextImpl::GetProfile()
{
    throw sdk::AccessDenied(_granted, sdk::Access::Profile);
}

const core::Vault& ContextImpl::GetVault()
{
    throw sdk::AccessDenied(_granted, sdk::Access::Read);
}

core::Vault& ContextImpl::EditVault()
{
    throw sdk::AccessDenied(_granted, sdk::Access::Write);
}

bool ContextImpl::Confirm(std::string_view)
{
    throw sdk::Error(sdk::ExitCode::NeedsInteraction, "confirmations are not available yet");
}

Shell& ContextImpl::GetShell() const noexcept
{
    return _shell;
}

ContextImpl& ContextImpl::From(sdk::Context& context) noexcept
{
    return static_cast<ContextImpl&>(context);
}

} // namespace pash::shell
