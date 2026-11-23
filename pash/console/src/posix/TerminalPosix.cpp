// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "pash/console/Terminal.h"

#include <unistd.h>

namespace pash::console
{

bool IsTty(Stream stream) noexcept
{
    switch (stream)
    {
    case Stream::In:
        return isatty(STDIN_FILENO) == 1;
    case Stream::Out:
        return isatty(STDOUT_FILENO) == 1;
    case Stream::Err:
        return isatty(STDERR_FILENO) == 1;
    }
    return false;
}

void InitializeTerminal() noexcept
{
    // POSIX terminals already speak UTF-8 and ANSI escapes.
}

} // namespace pash::console

#endif // defined(PASH_PLATFORM_POSIX)
