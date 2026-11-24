#include "pash/console/Terminal.h"

namespace pash::console
{

Terminal::~Terminal() = default;

RawMode::RawMode(Terminal& terminal, RawKind kind) : _terminal(terminal)
{
    _terminal.EnterRawMode(kind);
}

RawMode::~RawMode()
{
    _terminal.LeaveRawMode();
}

} // namespace pash::console
