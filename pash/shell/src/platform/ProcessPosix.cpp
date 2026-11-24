// Process spawning on POSIX. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "platform/Platform.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ; // NOLINT: declared by POSIX, not by any header on every system

namespace pash::shell::platform
{

namespace
{

/**
 * @brief A file descriptor, closed on destruction.
 */
class Descriptor
{
public:
    Descriptor() noexcept = default;

    explicit Descriptor(int fd) noexcept : _fd(fd)
    {
    }

    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;

    ~Descriptor()
    {
        Close();
    }

    int Get() const noexcept
    {
        return _fd;
    }

    void Reset(int fd) noexcept
    {
        Close();
        _fd = fd;
    }

    void Close() noexcept
    {
        if (_fd >= 0)
        {
            close(_fd);
            _fd = -1;
        }
    }

private:
    int _fd = -1;
};

std::error_code LastError() noexcept
{
    return { errno, std::generic_category() };
}

/**
 * @brief A pipe whose ends are close-on-exec, so no other child inherits them.
 */
void MakePipe(Descriptor& readEnd, Descriptor& writeEnd)
{
    int fds[2] = { -1, -1 };
#ifdef PASH_PLATFORM_LINUX
    if (pipe2(fds, O_CLOEXEC) != 0)
    {
        throw core::IoError("cannot create a pipe", LastError());
    }
#else
    if (pipe(fds) != 0)
    {
        throw core::IoError("cannot create a pipe", LastError());
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
#endif
    readEnd.Reset(fds[0]);
    writeEnd.Reset(fds[1]);
}

/**
 * @brief pash's environment with the overrides applied, as "NAME=value" strings.
 */
std::vector<std::string> BuildEnvironment(const std::vector<std::pair<std::string, std::string>>& overrides)
{
    std::vector<std::string> result;
    for (char** entry = environ; entry && *entry; ++entry)
    {
        const std::string_view text(*entry);
        const std::string_view name = text.substr(0, text.find('='));
        bool replaced = false;
        for (const auto& [key, value] : overrides)
        {
            replaced = replaced || key == name;
        }
        if (!replaced)
        {
            result.emplace_back(text);
        }
    }
    for (const auto& [key, value] : overrides)
    {
        result.push_back(key + "=" + value);
    }
    return result;
}

std::vector<char*> Pointers(std::vector<std::string>& strings)
{
    std::vector<char*> pointers;
    pointers.reserve(strings.size() + 1);
    for (std::string& s : strings)
    {
        pointers.push_back(s.data());
    }
    pointers.push_back(nullptr);
    return pointers;
}

/**
 * @brief Releases posix_spawn's file actions and attributes.
 */
struct SpawnState
{
    posix_spawn_file_actions_t actions{};
    posix_spawnattr_t attributes{};
    bool actionsReady = false;
    bool attributesReady = false;

    ~SpawnState()
    {
        if (actionsReady)
        {
            posix_spawn_file_actions_destroy(&actions);
        }
        if (attributesReady)
        {
            posix_spawnattr_destroy(&attributes);
        }
    }
};

void Check(int rc, const char* what)
{
    if (rc != 0)
    {
        throw core::IoError(std::string("cannot prepare the child process: ") + what,
                            std::error_code(rc, std::generic_category()));
    }
}

/**
 * @brief Ignore SIGPIPE while it lives, so writing to a child that exited early fails with EPIPE instead of
 * killing pash.
 */
class IgnoreSigpipe
{
public:
    IgnoreSigpipe() noexcept
    {
        struct sigaction ignore = {};
        ignore.sa_handler = SIG_IGN;
        sigemptyset(&ignore.sa_mask);
        _saved = sigaction(SIGPIPE, &ignore, &_previous) == 0;
    }

    IgnoreSigpipe(const IgnoreSigpipe&) = delete;
    IgnoreSigpipe& operator=(const IgnoreSigpipe&) = delete;

    ~IgnoreSigpipe()
    {
        if (_saved)
        {
            sigaction(SIGPIPE, &_previous, nullptr);
        }
    }

private:
    struct sigaction _previous = {};
    bool _saved = false;
};

void WriteAll(int fd, std::string_view data)
{
    const IgnoreSigpipe ignore;
    while (!data.empty())
    {
        const ssize_t n = write(fd, data.data(), data.size());
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return; // the child stopped reading; its exit status tells the rest
        }
        data.remove_prefix(static_cast<std::size_t>(n));
    }
}

bool ReadAll(int fd, console::SecretSink& out, std::size_t limit)
{
    std::array<char, 4096> buffer{};
    bool truncated = false;
    for (;;)
    {
        const ssize_t n = read(fd, buffer.data(), buffer.size());
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }
        if (n == 0)
        {
            break;
        }
        const std::size_t room = limit - std::min(limit, out.Size());
        const std::size_t keep = std::min(room, static_cast<std::size_t>(n));
        truncated = truncated || keep < static_cast<std::size_t>(n);
        out.Append(std::string_view(buffer.data(), keep));
    }
    algo::SecureWipe(buffer.data(), buffer.size());
    return truncated;
}

} // namespace

SpawnResult Spawn(const SpawnSpec& spec)
{
    if (spec.argv.empty())
    {
        throw std::invalid_argument("Spawn: no program given");
    }
    if (spec.input && spec.output)
    {
        throw std::invalid_argument("Spawn: input and output cannot both be connected");
    }

    Descriptor null(open("/dev/null", O_RDWR | O_CLOEXEC));
    if (null.Get() < 0)
    {
        throw core::IoError("cannot open /dev/null", LastError());
    }

    Descriptor inRead, inWrite, outRead, outWrite;
    if (spec.input)
    {
        MakePipe(inRead, inWrite);
    }
    if (spec.output)
    {
        MakePipe(outRead, outWrite);
    }

    SpawnState state;
    Check(posix_spawn_file_actions_init(&state.actions), "file actions");
    state.actionsReady = true;
    Check(posix_spawnattr_init(&state.attributes), "attributes");
    state.attributesReady = true;

    // dup2 clears close-on-exec on the target, so exactly these descriptors reach the child.
    Check(posix_spawn_file_actions_adddup2(&state.actions, spec.input ? inRead.Get() : null.Get(), STDIN_FILENO),
          "stdin");
    if (spec.output)
    {
        Check(posix_spawn_file_actions_adddup2(&state.actions, outWrite.Get(), STDOUT_FILENO), "stdout");
    }
    else if (spec.stdoutMode == ChildStream::Null)
    {
        Check(posix_spawn_file_actions_adddup2(&state.actions, null.Get(), STDOUT_FILENO), "stdout");
    }
    if (spec.stderrMode == ChildStream::Null)
    {
        Check(posix_spawn_file_actions_adddup2(&state.actions, null.Get(), STDERR_FILENO), "stderr");
    }

    // The child starts with no blocked signals and the default SIGPIPE, whatever pash is doing at the moment.
    sigset_t none;
    sigemptyset(&none);
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    Check(posix_spawnattr_setsigmask(&state.attributes, &none), "signal mask");
    Check(posix_spawnattr_setsigdefault(&state.attributes, &defaults), "signal defaults");
    short flags = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
#ifdef POSIX_SPAWN_SETSID
    if (spec.detached)
    {
        flags |= POSIX_SPAWN_SETSID;
    }
#endif
    Check(posix_spawnattr_setflags(&state.attributes, flags), "flags");

    std::vector<std::string> argv = spec.argv;
    std::vector<std::string> environment = BuildEnvironment(spec.environment);
    std::vector<char*> argvPointers = Pointers(argv);
    std::vector<char*> environmentPointers = Pointers(environment);

    pid_t pid = -1;
    const int rc = posix_spawnp(&pid, argv.front().c_str(), &state.actions, &state.attributes, argvPointers.data(),
                                environmentPointers.data());
    inRead.Close();
    outWrite.Close();
    null.Close();
    if (rc != 0)
    {
        throw core::IoError("cannot run '" + spec.argv.front() + "'", std::error_code(rc, std::generic_category()));
    }

    SpawnResult result;
    if (spec.input)
    {
        WriteAll(inWrite.Get(), *spec.input);
        inWrite.Close();
    }
    if (spec.output)
    {
        result.outputTruncated = ReadAll(outRead.Get(), *spec.output, spec.maxOutput);
        outRead.Close();
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno != EINTR)
        {
            throw core::IoError("cannot wait for '" + spec.argv.front() + "'", LastError());
        }
    }
    if (WIFEXITED(status))
    {
        result.exitCode = WEXITSTATUS(status);
    }
    else if (WIFSIGNALED(status))
    {
        result.exitCode = 128 + WTERMSIG(status);
    }
    return result;
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_POSIX)
