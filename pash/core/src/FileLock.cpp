#include "pash/core/FileLock.h"

#include "FileLockInternal.h"

#include <utility>

namespace pash::core
{

FileLock::FileLock(std::filesystem::path path, LockMode mode, std::intptr_t handle) noexcept
    : _path(std::move(path)), _mode(mode), _handle(handle)
{
}

FileLock FileLock::Acquire(const std::filesystem::path& file, LockMode mode, std::chrono::milliseconds timeout)
{
    std::filesystem::path path = file;
    const std::intptr_t handle = detail::AcquireLock(path, mode, timeout);
    return FileLock(std::move(path), mode, handle);
}

FileLock::FileLock(FileLock&& other) noexcept
    : _path(std::move(other._path)), _mode(other._mode), _handle(std::exchange(other._handle, detail::kNoLock))
{
    other._path.clear();
}

FileLock& FileLock::operator=(FileLock&& other) noexcept
{
    if (this != &other)
    {
        Release();
        _path = std::move(other._path);
        other._path.clear();
        _mode = other._mode;
        _handle = std::exchange(other._handle, detail::kNoLock);
    }
    return *this;
}

FileLock::~FileLock()
{
    Release();
}

void FileLock::Release() noexcept
{
    if (_handle != detail::kNoLock)
    {
        detail::ReleaseLock(std::exchange(_handle, detail::kNoLock));
        _path.clear();
    }
}

bool FileLock::Held() const noexcept
{
    return _handle != detail::kNoLock;
}

} // namespace pash::core
