#include "ServicesImpl.h"

#include <pash/sdk/Error.h>

#include <utility>

namespace pash::shell
{

ServicesImpl::~ServicesImpl() = default;

void ServicesImpl::SetClipboard(sdk::Clipboard* clipboard) noexcept
{
    _clipboard = clipboard;
}

void ServicesImpl::SetNestedRunner(NestedRunner runner)
{
    _nested = std::move(runner);
}

sdk::Clipboard& ServicesImpl::GetClipboard()
{
    if (!_clipboard)
    {
        throw sdk::Error(sdk::ExitCode::Error, "no clipboard is available");
    }
    return *_clipboard;
}

sdk::ExitCode ServicesImpl::RunNested(const sdk::NestedShellSpec& spec)
{
    if (!_nested)
    {
        throw sdk::Error(sdk::ExitCode::Error, "nested shells are not available");
    }
    return _nested(spec);
}

} // namespace pash::shell
