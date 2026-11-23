// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "pash/console/Terminal.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pash::console
{

namespace
{

HANDLE HandleOf(Stream stream) noexcept
{
    switch (stream)
    {
    case Stream::In:
        return GetStdHandle(STD_INPUT_HANDLE);
    case Stream::Out:
        return GetStdHandle(STD_OUTPUT_HANDLE);
    case Stream::Err:
        return GetStdHandle(STD_ERROR_HANDLE);
    }
    return INVALID_HANDLE_VALUE;
}

void EnableVirtualTerminal(HANDLE handle) noexcept
{
    DWORD mode = 0;
    if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode))
    {
        SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}

} // namespace

bool IsTty(Stream stream) noexcept
{
    HANDLE handle = HandleOf(stream);
    DWORD mode = 0;
    // GetConsoleMode only succeeds on console handles; files and pipes fail.
    return handle != INVALID_HANDLE_VALUE && handle != nullptr && GetConsoleMode(handle, &mode) != 0;
}

void InitializeTerminal() noexcept
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    EnableVirtualTerminal(GetStdHandle(STD_OUTPUT_HANDLE));
    EnableVirtualTerminal(GetStdHandle(STD_ERROR_HANDLE));
}

} // namespace pash::console

#endif // defined(PASH_PLATFORM_WINDOWS)
