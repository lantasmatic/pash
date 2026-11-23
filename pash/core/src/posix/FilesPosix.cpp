// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "pash/core/Files.h"

#include "pash/core/Error.h"

#include "../FilesInternal.h"
#include "../Text.h"

#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace pash::core
{

namespace
{

using detail::QuotePath;

std::error_code LastError() noexcept
{
    return { errno, std::generic_category() };
}

/**
 * @brief Closes a descriptor when it goes out of scope.
 */
class Descriptor
{
public:
    explicit Descriptor(int fd) noexcept : _fd(fd)
    {
    }

    ~Descriptor()
    {
        if (_fd >= 0)
        {
            ::close(_fd);
        }
    }

    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;

    int Get() const noexcept
    {
        return _fd;
    }

    /**
     * @brief Close now and report whether it worked; a failed close can mean lost writes.
     */
    bool Close() noexcept
    {
        const int fd = _fd;
        _fd = -1;
        return ::close(fd) == 0;
    }

private:
    int _fd;
};

int OpenRetrying(const char* path, int flags, mode_t mode = 0) noexcept
{
    int fd = -1;
    do
    {
        fd = ::open(path, flags, mode);
    } while (fd < 0 && errno == EINTR);
    return fd;
}

/**
 * @brief Flush a file to the disk. On Apple, fsync() only reaches the drive's cache; F_FULLFSYNC goes further.
 */
bool SyncFile(int fd) noexcept
{
#ifdef F_FULLFSYNC
    if (::fcntl(fd, F_FULLFSYNC) == 0)
    {
        return true;
    }
#endif
    return ::fsync(fd) == 0;
}

void SyncDirectory(const std::filesystem::path& directory) noexcept
{
#ifdef O_DIRECTORY
    const int flags = O_RDONLY | O_CLOEXEC | O_DIRECTORY;
#else
    const int flags = O_RDONLY | O_CLOEXEC;
#endif
    const int fd = OpenRetrying(directory.c_str(), flags);
    if (fd >= 0)
    {
        SyncFile(fd);
        ::close(fd);
    }
}

/**
 * @brief Remove the temporary file and report the failure. The error code is taken before unlink() can change errno.
 */
[[noreturn]] void FailWrite(const std::filesystem::path& temporary, const std::filesystem::path& file,
                            const std::string& what, std::error_code code)
{
    ::unlink(temporary.c_str());
    throw IoError(what + " " + QuotePath(file), code);
}

} // namespace

std::vector<std::byte> ReadFile(const std::filesystem::path& file, std::size_t maxSize)
{
    Descriptor fd(OpenRetrying(file.c_str(), O_RDONLY | O_CLOEXEC));
    if (fd.Get() < 0)
    {
        if (errno == ENOENT)
        {
            throw NotFound("no such file " + QuotePath(file));
        }
        throw IoError("cannot open " + QuotePath(file), LastError());
    }

    struct stat info{};
    if (::fstat(fd.Get(), &info) != 0)
    {
        throw IoError("cannot read " + QuotePath(file), LastError());
    }
    if (!S_ISREG(info.st_mode))
    {
        throw IoError("cannot read " + QuotePath(file) + ": not a regular file");
    }
    if (static_cast<std::uintmax_t>(info.st_size) > maxSize)
    {
        throw IoError("cannot read " + QuotePath(file) + ": it is larger than " + std::to_string(maxSize) + " bytes");
    }

    std::vector<std::byte> bytes(static_cast<std::size_t>(info.st_size));
    std::size_t done = 0;
    while (done < bytes.size())
    {
        const ssize_t got = ::read(fd.Get(), bytes.data() + done, bytes.size() - done);
        if (got < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            throw IoError("cannot read " + QuotePath(file), LastError());
        }
        if (got == 0)
        {
            break; // the file shrank while we read it
        }
        done += static_cast<std::size_t>(got);
    }
    bytes.resize(done);
    return bytes;
}

void WriteFileAtomically(const std::filesystem::path& file, std::span<const std::byte> bytes)
{
    const std::filesystem::path temporary = detail::TemporaryPathFor(file);
    Descriptor fd(OpenRetrying(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (fd.Get() < 0)
    {
        throw IoError("cannot write " + QuotePath(file), LastError());
    }

    std::size_t done = 0;
    while (done < bytes.size())
    {
        const ssize_t wrote = ::write(fd.Get(), bytes.data() + done, bytes.size() - done);
        if (wrote < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            FailWrite(temporary, file, "cannot write", LastError());
        }
        done += static_cast<std::size_t>(wrote);
    }
    if (!SyncFile(fd.Get()))
    {
        FailWrite(temporary, file, "cannot flush", LastError());
    }
    if (!fd.Close())
    {
        FailWrite(temporary, file, "cannot write", LastError());
    }
    if (::rename(temporary.c_str(), file.c_str()) != 0)
    {
        FailWrite(temporary, file, "cannot replace", LastError());
    }

    // The replacement has happened; making the rename itself durable is best effort.
    std::filesystem::path directory = file.parent_path();
    SyncDirectory(directory.empty() ? std::filesystem::path(".") : directory);
}

} // namespace pash::core

#endif // defined(PASH_PLATFORM_POSIX)
