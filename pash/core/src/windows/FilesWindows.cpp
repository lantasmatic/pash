// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "pash/core/Files.h"

#include "pash/core/Error.h"

#include "../FilesInternal.h"
#include "../Text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

namespace pash::core
{

namespace
{

using detail::QuotePath;

std::error_code LastError() noexcept
{
    return { static_cast<int>(::GetLastError()), std::system_category() };
}

/**
 * @brief Closes a handle when it goes out of scope.
 */
class Handle
{
public:
    explicit Handle(HANDLE handle) noexcept : _handle(handle)
    {
    }

    ~Handle()
    {
        if (Valid())
        {
            ::CloseHandle(_handle);
        }
    }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    bool Valid() const noexcept
    {
        return _handle != INVALID_HANDLE_VALUE;
    }

    HANDLE Get() const noexcept
    {
        return _handle;
    }

    bool Close() noexcept
    {
        const HANDLE handle = _handle;
        _handle = INVALID_HANDLE_VALUE;
        return ::CloseHandle(handle) != 0;
    }

private:
    HANDLE _handle;
};

[[noreturn]] void FailWrite(const std::filesystem::path& temporary, const std::filesystem::path& file,
                            const std::string& what, std::error_code code)
{
    ::DeleteFileW(temporary.c_str());
    throw IoError(what + " " + QuotePath(file), code);
}

} // namespace

std::vector<std::byte> ReadFile(const std::filesystem::path& file, std::size_t maxSize)
{
    // Share everything, so a writer can still replace the file while it is being read.
    Handle handle(::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!handle.Valid())
    {
        const DWORD error = ::GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        {
            throw NotFound("no such file " + QuotePath(file));
        }
        throw IoError("cannot open " + QuotePath(file), { static_cast<int>(error), std::system_category() });
    }
    if (::GetFileType(handle.Get()) != FILE_TYPE_DISK)
    {
        throw IoError("cannot read " + QuotePath(file) + ": not a regular file");
    }

    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(handle.Get(), &size))
    {
        throw IoError("cannot read " + QuotePath(file), LastError());
    }
    if (static_cast<std::uint64_t>(size.QuadPart) > maxSize)
    {
        throw IoError("cannot read " + QuotePath(file) + ": it is larger than " + std::to_string(maxSize) + " bytes");
    }

    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t done = 0;
    while (done < bytes.size())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - done, 1u << 30));
        DWORD got = 0;
        if (!::ReadFile(handle.Get(), bytes.data() + done, chunk, &got, nullptr))
        {
            throw IoError("cannot read " + QuotePath(file), LastError());
        }
        if (got == 0)
        {
            break; // the file shrank while we read it
        }
        done += got;
    }
    bytes.resize(done);
    return bytes;
}

void WriteFileAtomically(const std::filesystem::path& file, std::span<const std::byte> bytes)
{
    const std::filesystem::path temporary = detail::TemporaryPathFor(file);
    // Not inheritable (no security attributes), not shared, and never an existing file.
    Handle handle(
        ::CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!handle.Valid())
    {
        throw IoError("cannot write " + QuotePath(file), LastError());
    }

    std::size_t done = 0;
    while (done < bytes.size())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - done, 1u << 30));
        DWORD wrote = 0;
        if (!::WriteFile(handle.Get(), bytes.data() + done, chunk, &wrote, nullptr))
        {
            FailWrite(temporary, file, "cannot write", LastError());
        }
        done += wrote;
    }
    if (!::FlushFileBuffers(handle.Get()))
    {
        FailWrite(temporary, file, "cannot flush", LastError());
    }
    if (!handle.Close())
    {
        FailWrite(temporary, file, "cannot write", LastError());
    }

    // Antivirus scanners, the search indexer and sync clients open files briefly without FILE_SHARE_DELETE, which makes
    // the replacement fail for a moment. Retry those failures for about two seconds.
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!::MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        const DWORD error = ::GetLastError();
        const bool transient = error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION;
        if (!transient || std::chrono::steady_clock::now() >= deadline)
        {
            FailWrite(temporary, file, "cannot replace", { static_cast<int>(error), std::system_category() });
        }
        std::this_thread::sleep_for(50ms);
    }
}

} // namespace pash::core

#endif // defined(PASH_PLATFORM_WINDOWS)
