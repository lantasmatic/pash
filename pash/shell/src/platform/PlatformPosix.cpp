// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "platform/Platform.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>

#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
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

std::optional<std::filesystem::path> UserHome(const EnvironmentLookup& env)
{
    std::optional<std::string> home = env("HOME");
    if (!home || home->empty() || home->front() != '/')
    {
        home.reset();
        // HOME is unset, for example in a service: fall back to the password database.
        std::array<char, 4096> buffer{};
        struct passwd entry = {};
        struct passwd* result = nullptr;
        if (getpwuid_r(geteuid(), &entry, buffer.data(), buffer.size(), &result) == 0 && result && result->pw_dir &&
            result->pw_dir[0] == '/')
        {
            home = result->pw_dir;
        }
    }

    return home;
}

std::optional<std::filesystem::path> DefaultDataHome(const EnvironmentLookup& env)
{
#ifndef PASH_PLATFORM_MACOS
    // XDG Base Directory: a relative value is invalid and ignored.
    if (const auto xdg = env("XDG_DATA_HOME"); xdg && !xdg->empty() && xdg->front() == '/')
    {
        return std::filesystem::path(*xdg) / "pash";
    }
#endif
    const auto home = UserHome(env);
    if (!home)
    {
        return std::nullopt;
    }
#ifdef PASH_PLATFORM_MACOS
    return *home / "Library" / "Application Support" / "pash";
#else
    return *home / ".local" / "share" / "pash";
#endif
}

bool CreatePrivateDirectory(const std::filesystem::path& directory)
{
    if (mkdir(directory.c_str(), 0700) == 0)
    {
        return true;
    }
    const int error = errno;
    struct stat info = {};
    if (error == EEXIST && stat(directory.c_str(), &info) == 0 && S_ISDIR(info.st_mode))
    {
        return false;
    }
    throw core::IoError("cannot create the directory '" + directory.string() + "'",
                        std::error_code(error, std::generic_category()));
}

bool ReadLineFromFd(int fd, console::SecretSink& out)
{
    out.Clear();
    bool any = false;
    char c = 0;
    for (;;)
    {
        const ssize_t n = read(fd, &c, 1);
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            const int error = errno;
            algo::SecureWipe(&c, sizeof c);
            out.Clear();
            throw core::IoError("cannot read file descriptor " + std::to_string(fd),
                                std::error_code(error, std::generic_category()));
        }
        if (n == 0 || c == '\n')
        {
            break;
        }
        any = true;
        out.Append(std::string_view(&c, 1));
    }
    const bool lineFeed = c == '\n';
    algo::SecureWipe(&c, sizeof c);
    if (!out.Empty() && out.View().back() == '\r')
    {
        out.Truncate(out.Size() - 1);
    }
    return any || lineFeed;
}

void RemoveTree(const std::filesystem::path& directory)
{
    // A read-only file goes with its directory on POSIX: only the directory's permissions count.
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    if (error)
    {
        throw core::IoError("cannot remove '" + directory.string() + "'", error);
    }
}

std::optional<std::filesystem::path> FindProgram(std::string_view name)
{
    if (name.empty())
    {
        return std::nullopt;
    }
    const auto runnable = [](const std::filesystem::path& file) {
        struct stat info = {};
        return stat(file.c_str(), &info) == 0 && S_ISREG(info.st_mode) && access(file.c_str(), X_OK) == 0;
    };
    if (name.find('/') != std::string_view::npos)
    {
        const std::filesystem::path file(name);
        return runnable(file) ? std::optional(file) : std::nullopt;
    }

    // Like execvp: an unset PATH means the system's default directories. Empty entries (the current directory) are
    // skipped.
    const char* variable = std::getenv("PATH");
    std::string_view path = variable ? std::string_view(variable) : std::string_view("/usr/bin:/bin");
    while (!path.empty())
    {
        const std::size_t colon = path.find(':');
        const std::string_view directory = path.substr(0, colon);
        if (!directory.empty() && directory.front() == '/')
        {
            const std::filesystem::path file = std::filesystem::path(directory) / name;
            if (runnable(file))
            {
                return file;
            }
        }
        if (colon == std::string_view::npos)
        {
            break;
        }
        path.remove_prefix(colon + 1);
    }
    return std::nullopt;
}

bool Daemonize() noexcept
{
    const pid_t pid = fork();
    if (pid < 0)
    {
        return false;
    }
    if (pid > 0)
    {
        _exit(0); // the parent: whoever started us stops waiting now
    }
    setsid();
    if (chdir("/") != 0)
    {
        // Not fatal: only a directory that would stay busy.
    }
    // Nothing may keep the caller's pipes open: whoever reads them would wait for us.
    const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (null >= 0)
    {
        dup2(null, STDIN_FILENO);
        dup2(null, STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
        close(null);
    }
    return true;
}

std::string HostName()
{
    std::array<char, 256> buffer{};
    if (gethostname(buffer.data(), buffer.size() - 1) != 0)
    {
        return {};
    }
    return std::string(buffer.data());
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_POSIX)
