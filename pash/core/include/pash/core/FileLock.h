/**
 * @file FileLock.h
 * @brief Advisory locks on a lock file (ARCHITECTURE.md §5.5, §6.7). For the shell; plugins never take locks.
 */

#pragma once

#include "pash/core/Export.h"

#include <chrono>
#include <cstdint>
#include <filesystem>

namespace pash::core
{

enum class LockMode : std::uint8_t
{
    Shared,    ///< readers: any number at once
    Exclusive, ///< one writer, and no readers
};

/**
 * @brief A held advisory lock on a file: `flock` on POSIX, `LockFileEx` on Windows. Released on destruction.
 * @details
 * - The lock file is created if it is missing (mode 0600), but its directory is not.
 * - The handle is close-on-exec (POSIX) or not inheritable (Windows), so child processes such as `git` and its
 *   background helpers never keep the lock alive.
 * - On POSIX the lock is checked after it is taken: if the file was deleted or replaced meanwhile, it is opened and
 *   locked again, so two processes never both hold "the" lock. On Windows the file cannot be deleted while it is held.
 * - Locks conflict between handles even inside one process. Taking a conflicting lock on a file this process already
 *   holds waits until the timeout, so release before nesting (ARCHITECTURE.md §5.7).
 * - flock is unreliable on network filesystems such as NFS.
 * - Not thread-safe.
 * @ingroup core_api
 */
class PASH_CORE_API FileLock
{
public:
    /**
     * @brief No lock.
     */
    FileLock() noexcept = default;

    /**
     * @brief Take a lock, waiting up to timeout for conflicting holders to release it.
     * @param file The file to lock; created if it is missing.
     * @param mode Shared or exclusive.
     * @param timeout Zero tries once.
     * @throws BusyError If the lock is still held elsewhere after the timeout. NotFound If the directory does not
     * exist. IoError For any other failure.
     */
    [[nodiscard]] static FileLock Acquire(const std::filesystem::path& file, LockMode mode,
                                          std::chrono::milliseconds timeout);

    FileLock(FileLock&& other) noexcept;
    FileLock& operator=(FileLock&& other) noexcept;
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    ~FileLock();

    /**
     * @brief Release the lock now. Does nothing if none is held.
     */
    void Release() noexcept;

    bool Held() const noexcept;

    /**
     * @brief The mode of the held lock; meaningless if none is held.
     */
    LockMode Mode() const noexcept
    {
        return _mode;
    }

    /**
     * @brief The lock file; empty if none is held.
     */
    const std::filesystem::path& Path() const noexcept
    {
        return _path;
    }

private:
    FileLock(std::filesystem::path path, LockMode mode, std::intptr_t handle) noexcept;

    std::filesystem::path _path;
    LockMode _mode = LockMode::Shared;
    std::intptr_t _handle = -1; // a POSIX descriptor or a Windows HANDLE
};

} // namespace pash::core
