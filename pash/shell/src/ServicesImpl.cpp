#include "ServicesImpl.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Secret.h>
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

void ServicesImpl::SetInputReader(InputReader reader)
{
    _input = std::move(reader);
}

bool ServicesImpl::ReadInputLine(console::SecretSink& out)
{
    out.Clear();
    return _input && _input(out);
}

void ServicesImpl::ReadInput(console::SecretSink& out, std::size_t limit)
{
    out.Clear();
    if (!_input)
    {
        return;
    }
    algo::SecureString line;
    console::SecretSinkFor sink(line);
    for (bool first = true; _input(sink); first = false)
    {
        if (out.Size() + line.Size() + (first ? 0 : 1) > limit)
        {
            out.Clear();
            throw sdk::Error(sdk::ExitCode::Error, "the input is longer than " + std::to_string(limit) + " bytes");
        }
        if (!first)
        {
            out.Append("\n");
        }
        out.Append(line.View());
    }
}

} // namespace pash::shell
