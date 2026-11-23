// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "pash/core/Error.h"

#include "../FileLockInternal.h"
#include "../Text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <thread>

namespace pash::core::detail
{

namespace
{

[[noreturn]] void Busy(const std::filesystem::path& file)
{
    throw BusyError("the vault is in use by another pash process (lock " + QuotePath(file) + ")");
}

} // namespace

std::intptr_t AcquireLock(const std::filesystem::path& file, LockMode mode, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    // No FILE_SHARE_DELETE: a lock file cannot be deleted or renamed while anyone holds it. No security attributes: the
    // handle is not inherited by child processes.
    HANDLE handle = INVALID_HANDLE_VALUE;
    while (true)
    {
        handle = ::CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE)
        {
            break;
        }
        const DWORD error = ::GetLastError();
        if (error == ERROR_PATH_NOT_FOUND)
        {
            throw NotFound("no such directory " + QuotePath(file.parent_path()));
        }
        // A sharing violation or a pending delete: someone is removing or holding the file in an incompatible way.
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED)
        {
            throw IoError("cannot open the lock file " + QuotePath(file),
                          { static_cast<int>(error), std::system_category() });
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            Busy(file);
        }
        std::this_thread::sleep_for(PollInterval(deadline));
    }

    const DWORD flags = LOCKFILE_FAIL_IMMEDIATELY | (mode == LockMode::Exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0);
    while (true)
    {
        OVERLAPPED overlapped{};
        if (::LockFileEx(handle, flags, 0, MAXDWORD, MAXDWORD, &overlapped))
        {
            return reinterpret_cast<std::intptr_t>(handle);
        }
        const DWORD error = ::GetLastError();
        if (error != ERROR_LOCK_VIOLATION && error != ERROR_IO_PENDING)
        {
            ::CloseHandle(handle);
            throw IoError("cannot lock " + QuotePath(file), { static_cast<int>(error), std::system_category() });
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            ::CloseHandle(handle);
            Busy(file);
        }
        std::this_thread::sleep_for(PollInterval(deadline));
    }
}

void ReleaseLock(std::intptr_t value) noexcept
{
    const HANDLE handle = reinterpret_cast<HANDLE>(value);
    OVERLAPPED overlapped{};
    ::UnlockFileEx(handle, 0, MAXDWORD, MAXDWORD, &overlapped);
    ::CloseHandle(handle);
}

} // namespace pash::core::detail

#endif // defined(PASH_PLATFORM_WINDOWS)
