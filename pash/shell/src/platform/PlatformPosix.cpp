// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "platform/Platform.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <system_error>

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef PASH_PLATFORM_LINUX
#include <sys/prctl.h>
#endif

#ifdef PASH_PLATFORM_MACOS
#include <cstdint>

#include <mach-o/dyld.h>
#endif

namespace pash::shell::platform
{

namespace
{

/**
 * @brief Why a file or directory is not safe to load plugins from, or an empty string.
 */
std::string CheckOwnership(const std::filesystem::path& path, const struct stat& info)
{
    if (info.st_uid != 0 && info.st_uid != geteuid())
    {
        return "'" + path.string() + "' is owned by another user";
    }
    if (info.st_mode & S_IWOTH)
    {
        return "'" + path.string() + "' is writable by everyone";
    }
    if ((info.st_mode & S_IWGRP) && info.st_gid != getegid())
    {
        return "'" + path.string() + "' is writable by group " + std::to_string(info.st_gid);
    }
    return {};
}

} // namespace

std::filesystem::path ExecutablePath()
{
#ifdef PASH_PLATFORM_MACOS
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
    {
        throw std::runtime_error("_NSGetExecutablePath failed");
    }
    buffer.resize(std::strlen(buffer.c_str()));
    return std::filesystem::canonical(buffer);
#else
    return std::filesystem::read_symlink("/proc/self/exe");
#endif
}

void HardenProcess() noexcept
{
    // Never write the decrypted vault to a core file.
    struct rlimit noCore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &noCore);

#ifdef PASH_PLATFORM_LINUX
    // Also blocks ptrace attach and /proc/<pid>/mem access by other processes of the same user.
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif

    // Everything pash creates (vaults, backups, lock files) is private to the user.
    umask(077);
}

TrustVerdict CheckPluginTrust(const std::filesystem::path& file, const std::filesystem::path& root)
{
    const std::filesystem::path relative = file.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..")
    {
        return { false, "resolves outside the plugin directory" };
    }

    struct stat info = {};
    if (stat(file.c_str(), &info) != 0)
    {
        return { false, std::string("cannot inspect the file: ") + std::strerror(errno) };
    }
    if (!S_ISREG(info.st_mode))
    {
        return { false, "not a regular file" };
    }
    if (std::string reason = CheckOwnership(file, info); !reason.empty())
    {
        return { false, reason };
    }

    for (std::filesystem::path directory = file.parent_path();; directory = directory.parent_path())
    {
        if (stat(directory.c_str(), &info) != 0)
        {
            return { false, "cannot inspect '" + directory.string() + "': " + std::strerror(errno) };
        }
        if (std::string reason = CheckOwnership(directory, info); !reason.empty())
        {
            return { false, reason };
        }
        if (directory == root || directory == directory.parent_path())
        {
            break;
        }
    }

    return { true, {} };
}

std::optional<std::string> GetEnvironment(const char* name)
{
    const char* value = std::getenv(name);
    if (!value)
    {
        return std::nullopt;
    }
    return std::string(value);
}

void SetEnvironment(const char* name, const char* value)
{
    if (setenv(name, value, 1) != 0)
    {
        throw std::system_error(errno, std::generic_category(), "setenv failed");
    }
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_POSIX)
