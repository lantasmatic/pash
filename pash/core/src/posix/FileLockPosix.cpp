// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "pash/core/Error.h"

#include "../FileLockInternal.h"
#include "../Text.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace pash::core::detail
{

namespace
{

std::error_code LastError() noexcept
{
    return { errno, std::generic_category() };
}

[[noreturn]] void Busy(const std::filesystem::path& file)
{
    throw BusyError("the vault is in use by another pash process (lock " + QuotePath(file) + ")");
}

/**
 * @brief Whether fd still refers to the file at path: it may have been deleted or replaced while we waited.
 */
bool StillLinked(int fd, const std::filesystem::path& file) noexcept
{
    struct stat held{};
    struct stat current{};
    return ::fstat(fd, &held) == 0 && ::stat(file.c_str(), &current) == 0 && held.st_dev == current.st_dev &&
           held.st_ino == current.st_ino;
}

} // namespace

std::intptr_t AcquireLock(const std::filesystem::path& file, LockMode mode, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    const int operation = (mode == LockMode::Exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB;
    while (true)
    {
        // O_CLOEXEC: a child that inherited the descriptor would keep the lock after we release it.
        int fd = -1;
        do
        {
            fd = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0)
        {
            if (errno == ENOENT)
            {
                throw NotFound("no such directory " + QuotePath(file.parent_path()));
            }
            throw IoError("cannot open the lock file " + QuotePath(file), LastError());
        }

        bool locked = false;
        while (!locked)
        {
            if (::flock(fd, operation) == 0)
            {
                locked = true;
            }
            else if (errno == EINTR)
            {
                continue;
            }
            else if (errno == EWOULDBLOCK)
            {
                if (std::chrono::steady_clock::now() >= deadline)
                {
                    ::close(fd);
                    Busy(file);
                }
                std::this_thread::sleep_for(PollInterval(deadline));
            }
            else
            {
                const std::error_code code = LastError();
                ::close(fd);
                throw IoError("cannot lock " + QuotePath(file), code);
            }
        }

        if (StillLinked(fd, file))
        {
            return fd;
        }
        // We locked a file that was deleted or replaced while we waited; nobody else will look at it. Start over on
        // the file that is there now.
        ::close(fd);
        if (std::chrono::steady_clock::now() >= deadline)
        {
            Busy(file);
        }
    }
}

void ReleaseLock(std::intptr_t handle) noexcept
{
    // Closing the descriptor releases the flock.
    ::close(static_cast<int>(handle));
}

} // namespace pash::core::detail

#endif // defined(PASH_PLATFORM_POSIX)
