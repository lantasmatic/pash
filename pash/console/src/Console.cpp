#include "pash/console/Console.h"

#include "pash/console/Terminal.h"

#include <iostream>

namespace pash::console
{

Console::Console(std::ostream& out, std::ostream& err, bool interactive) noexcept
    : _out(&out), _err(&err), _interactive(interactive)
{
}

Console Console::Standard() noexcept
{
    return Console(std::cout, std::cerr, IsTty(Stream::In) && IsTty(Stream::Out));
}

std::ostream& Console::Out() const noexcept
{
    return *_out;
}

std::ostream& Console::Err() const noexcept
{
    return *_err;
}

bool Console::IsInteractive() const noexcept
{
    return _interactive;
}

} // namespace pash::console
