#include "pash/console/Error.h"

#include <string>

namespace pash::console
{

Error::Error(const std::string& message) : std::runtime_error(message)
{
}

Error::~Error() = default;

InterruptedError::InterruptedError() : Error("interrupted")
{
}

InterruptedError::~InterruptedError() = default;

NoTerminalError::NoTerminalError() : Error("needs a terminal, and none is available")
{
}

NoTerminalError::NoTerminalError(const std::string& reason)
    : Error("needs a terminal, and none is available: " + reason)
{
}

NoTerminalError::~NoTerminalError() = default;

TimeoutError::TimeoutError() : Error("nothing was typed for too long")
{
}

TimeoutError::~TimeoutError() = default;

} // namespace pash::console
