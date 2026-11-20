#include "ContextImpl.h"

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

Shell& ContextImpl::GetShell() const noexcept
{
    return _shell;
}

ContextImpl& ContextImpl::From(sdk::Context& context) noexcept
{
    return static_cast<ContextImpl&>(context);
}

} // namespace pash::shell
