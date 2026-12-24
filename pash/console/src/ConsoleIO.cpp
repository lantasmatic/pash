#include "pash/console/ConsoleIO.h"

#include "ConsoleAccess.h"
#include "Platform.h"

#include <iostream>
#include <utility>

namespace pash::console
{

struct Console::Impl
{
    Impl(std::ostream& out, std::ostream& err, ConsoleOptions options, TerminalOpener openTerminal)
        : out(&out), err(&err), options(std::move(options)), openTerminal(std::move(openTerminal))
    {
    }

    std::ostream* out;
    std::ostream* err;
    ConsoleOptions options;
    TerminalOpener openTerminal;
    std::unique_ptr<Terminal> terminal;
    bool terminalOpened = false;
    ColorDepth terminalColor = ColorDepth::None;
    detail::StatusWidget* status = nullptr;
};

Console::Console(std::ostream& out, std::ostream& err, ConsoleOptions options, TerminalOpener openTerminal)
    : _impl(std::make_unique<Impl>(out, err, options, std::move(openTerminal)))
{
    if (options.colorPolicy)
    {
        SetColorPolicy(*options.colorPolicy);
    }
    else
    {
        SetColors(ColorDepth::None, ColorDepth::None, ColorDepth::None);
    }
}

Console Console::Standard()
{
    ConsoleOptions options;
    options.outIsTerminal = IsTty(Stream::Out);
    options.errIsTerminal = IsTty(Stream::Err);
    options.interactive = IsTty(Stream::In) && options.outIsTerminal;
    options.unicode = detail::UnicodeOutput();
    options.colorPolicy = ColorPolicy::Auto;
    return Console(std::cout, std::cerr, options, &OpenControllingTerminal);
}

Console::~Console() = default;

void Console::SetColorPolicy(ColorPolicy policy)
{
    const std::string term = detail::GetEnvironment("TERM").value_or("");
    const std::string colorTerm = detail::GetEnvironment("COLORTERM").value_or("");
    const std::string noColor = detail::GetEnvironment("NO_COLOR").value_or("");
    SetColors(ResolveColor(policy, _impl->options.outIsTerminal, term, colorTerm, noColor),
              ResolveColor(policy, _impl->options.errIsTerminal, term, colorTerm, noColor),
              ResolveColor(policy, true, term, colorTerm, noColor));
}

void Console::SetColors(ColorDepth out, ColorDepth err, ColorDepth terminal)
{
    EnableColor(*_impl->out, out);
    EnableColor(*_impl->err, err);
    _impl->terminalColor = terminal;
}

std::ostream& Console::Out() const noexcept
{
    return *_impl->out;
}

std::ostream& Console::Err() const noexcept
{
    return *_impl->err;
}

bool Console::IsInteractive() const noexcept
{
    return _impl->options.interactive;
}

bool Console::OutIsTerminal() const noexcept
{
    return _impl->options.outIsTerminal;
}

bool Console::ErrIsTerminal() const noexcept
{
    return _impl->options.errIsTerminal;
}

Terminal* Console::GetTerminal()
{
    if (!_impl->terminalOpened)
    {
        _impl->terminalOpened = true;
        if (_impl->openTerminal)
        {
            _impl->terminal = _impl->openTerminal();
        }
    }
    return _impl->terminal.get();
}

ColorDepth Console::TerminalColor() const noexcept
{
    return _impl->terminalColor;
}

bool Console::Unicode() const noexcept
{
    return _impl->options.unicode;
}

void Console::Flush()
{
    _impl->out->flush();
    _impl->err->flush();
}

namespace detail
{

StatusWidget* ConsoleAccess::Status(Console& console) noexcept
{
    return console._impl->status;
}

bool ConsoleAccess::SetStatus(Console& console, StatusWidget* widget) noexcept
{
    if (console._impl->status && widget)
    {
        return false;
    }
    console._impl->status = widget;
    return true;
}

void ConsoleAccess::ClearStatus(Console& console, StatusWidget* widget) noexcept
{
    if (console._impl->status == widget)
    {
        console._impl->status = nullptr;
    }
}

StatusPause::StatusPause(Console& console) : _widget(ConsoleAccess::Status(console))
{
    if (_widget)
    {
        _widget->Hide();
    }
    console.Flush();
}

StatusPause::~StatusPause()
{
    if (_widget)
    {
        _widget->Show();
    }
}

} // namespace detail

} // namespace pash::console
