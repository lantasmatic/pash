// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "pash/console/Error.h"
#include "pash/console/KeyDecoder.h"
#include "pash/console/Secret.h"
#include "pash/console/Terminal.h"

#include "../Platform.h"
#include "../Wipe.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

namespace pash::console
{

namespace
{

using Clock = std::chrono::steady_clock;

constexpr std::string_view kBracketedPasteOn = "\x1b[?2004h";
constexpr std::string_view kBracketedPasteOff = "\x1b[?2004l";
constexpr std::string_view kCursorShow = "\x1b[?25h";
constexpr std::string_view kCursorHide = "\x1b[?25l";

constexpr std::chrono::milliseconds kEscapeTimeout{ 100 };
constexpr std::chrono::milliseconds kPasteTimeout{ 1000 };

// Signals whose default action ends the process. While the terminal is raw or its cursor hidden, pash restores it
// before the process dies, but only for signals nobody else handles.
constexpr int kFatalSignals[] = { SIGTERM, SIGHUP, SIGQUIT, SIGINT, SIGSEGV, SIGABRT, SIGBUS, SIGFPE };
constexpr std::size_t kFatalSignalCount = sizeof(kFatalSignals) / sizeof(kFatalSignals[0]);

// ---------- process-wide state, shared with the signal handlers
//
// A process has one controlling terminal, and only one Terminal object may have it in raw mode (or its cursor
// hidden) at a time, so this state is per process. Only lock-free atomics and the saved termios are touched from
// signal handlers.
struct SignalState
{
    std::atomic<int> fd{ -1 };                // the terminal to restore, or -1
    std::atomic<bool> modesChanged{ false };  // `original` holds settings to put back
    std::atomic<bool> outputChanged{ false }; // cursor hidden or bracketed paste on
    termios original{};
    std::atomic<int> wakeWrite{ -1 }; // self-pipe written by SIGWINCH and SIGCONT
    int wakeRead = -1;
    bool fatalInstalled[kFatalSignalCount] = {};
    bool winchInstalled = false;
    bool contInstalled = false;
    bool atExitRegistered = false;
};

SignalState g_state;

void RestoreSignalSafe() noexcept
{
    const int fd = g_state.fd.load();
    if (fd < 0)
    {
        return;
    }
    if (g_state.outputChanged.load())
    {
        static constexpr char kReset[] = "\x1b[?2004l\x1b[?25h";
        [[maybe_unused]] const ssize_t written = write(fd, kReset, sizeof(kReset) - 1);
    }
    if (g_state.modesChanged.load())
    {
        tcsetattr(fd, TCSANOW, &g_state.original);
    }
}

void OnFatalSignal(int signal)
{
    const int saved = errno;
    RestoreSignalSafe();
    // Only installed over SIG_DFL, so the default action is the right one to run now.
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    sigaction(signal, &action, nullptr);
    raise(signal); // delivered when this handler returns
    errno = saved;
}

void OnWakeSignal(int signal)
{
    const int saved = errno;
    const int fd = g_state.wakeWrite.load();
    if (fd >= 0)
    {
        const char reason = signal == SIGWINCH ? 'W' : 'C';
        [[maybe_unused]] const ssize_t written = write(fd, &reason, 1);
    }
    errno = saved;
}

void RestoreAtExit()
{
    RestoreSignalSafe();
}

bool IsHandler(int signal, void (*handler)(int)) noexcept
{
    struct sigaction current{};
    return sigaction(signal, nullptr, &current) == 0 && !(current.sa_flags & SA_SIGINFO) &&
           current.sa_handler == handler;
}

// Install a handler only where the disposition is still the default, so the shell's own handlers win.
bool InstallOverDefault(int signal, void (*handler)(int)) noexcept
{
    if (!IsHandler(signal, SIG_DFL))
    {
        return false;
    }
    struct sigaction action{};
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    return sigaction(signal, &action, nullptr) == 0;
}

void Uninstall(int signal, void (*handler)(int)) noexcept
{
    if (IsHandler(signal, handler))
    {
        struct sigaction action{};
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        sigaction(signal, &action, nullptr);
    }
}

void SetFlags(int fd, int flags) noexcept
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | flags);
    fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC);
}

void EnsureWakePipe() noexcept
{
    if (g_state.wakeRead >= 0)
    {
        return;
    }
    int fds[2];
    if (pipe(fds) != 0)
    {
        return;
    }
    SetFlags(fds[0], O_NONBLOCK);
    SetFlags(fds[1], O_NONBLOCK);
    g_state.wakeRead = fds[0];
    g_state.wakeWrite = fds[1];
}

void WriteAll(int fd, std::string_view bytes) noexcept
{
    while (!bytes.empty())
    {
        const ssize_t written = write(fd, bytes.data(), bytes.size());
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return; // nothing useful to do when the terminal is gone
        }
        bytes.remove_prefix(static_cast<std::size_t>(written));
    }
}

/**
 * @brief Wait until the terminal has input (or has hung up) or the wake pipe has a byte, for at most `waitMs`
 * milliseconds, or forever when it is negative.
 * @param wakeFd The read end of the wake pipe, or -1 for none.
 * @return As poll: the number of descriptors ready, 0 on a timeout, -1 with errno on an error.
 * @details macOS's poll does not support devices: on a terminal it returns at once with POLLNVAL, so a timed wait
 * would turn into a blocking read and never time out. select does work on terminals there.
 */
int WaitForInput(int fd, int wakeFd, int waitMs, bool& input, bool& woken) noexcept
{
    input = false;
    woken = false;
#ifdef PASH_PLATFORM_MACOS
    if (fd < FD_SETSIZE && wakeFd < FD_SETSIZE)
    {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(fd, &readable);
        if (wakeFd >= 0)
        {
            FD_SET(wakeFd, &readable);
        }
        timeval interval{};
        timeval* timeout = nullptr;
        if (waitMs >= 0)
        {
            interval.tv_sec = waitMs / 1000;
            interval.tv_usec = static_cast<decltype(interval.tv_usec)>((waitMs % 1000) * 1000);
            timeout = &interval;
        }
        const int ready = select(std::max(fd, wakeFd) + 1, &readable, nullptr, nullptr, timeout);
        if (ready > 0)
        {
            input = FD_ISSET(fd, &readable);
            woken = wakeFd >= 0 && FD_ISSET(wakeFd, &readable);
        }
        return ready;
    }
    // A descriptor too high for an fd_set: poll, which at least reads keys, if without timeouts.
#endif
    pollfd fds[2] = { { fd, POLLIN, 0 }, { wakeFd, POLLIN, 0 } };
    const nfds_t count = wakeFd >= 0 ? 2 : 1;
    const int ready = poll(fds, count, waitMs);
    if (ready > 0)
    {
        input = (fds[0].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) != 0;
        woken = count == 2 && (fds[1].revents & POLLIN) != 0;
    }
    return ready;
}

int ParsePositive(const std::optional<std::string>& text) noexcept
{
    if (!text || text->empty() || text->size() > 5)
    {
        return 0;
    }
    int value = 0;
    for (const char c : *text)
    {
        if (c < '0' || c > '9')
        {
            return 0;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

constexpr tcflag_t kRawInputFlags = BRKINT | ICRNL | INPCK | ISTRIP | IXON | INLCR | IGNCR;
constexpr tcflag_t kRawLocalFlags = ECHO | ICANON | ISIG | IEXTEN;

termios RawModes(const termios& base) noexcept
{
    termios raw = base;
    raw.c_iflag &= ~kRawInputFlags;
    raw.c_cflag &= ~(CSIZE | PARENB);
    raw.c_cflag |= CS8;
    raw.c_lflag &= ~kRawLocalFlags;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    // c_oflag stays: output post-processing (OPOST) is left as the user has it.
    return raw;
}

class PosixTerminal final : public Terminal
{
public:
    explicit PosixTerminal(int fd) : _fd(fd)
    {
        const auto term = detail::GetEnvironment("TERM");
        _vt = !term || *term != "dumb";
    }

    ~PosixTerminal() override
    {
        if (_rawDepth > 0)
        {
            _rawDepth = 1;
            LeaveRawMode();
        }
        if (_cursorHidden)
        {
            WriteAll(_fd, kCursorShow);
            _cursorHidden = false;
            UpdateActivation();
        }
        close(_fd);
    }

    PosixTerminal(const PosixTerminal&) = delete;
    PosixTerminal& operator=(const PosixTerminal&) = delete;

    std::optional<KeyEvent> ReadKey(std::optional<std::chrono::milliseconds> timeout) override
    {
        if (_closed)
        {
            return KeyEvent::Of(Key::Closed);
        }
        if (auto event = _decoder.Next())
        {
            return event;
        }

        std::optional<Clock::time_point> deadline;
        if (timeout)
        {
            deadline = Clock::now() + *timeout;
        }

        for (;;)
        {
            const Clock::time_point now = Clock::now();
            std::optional<Clock::time_point> escape;
            if (_decoder.Pending())
            {
                escape = now + (_decoder.InPaste() ? kPasteTimeout : kEscapeTimeout);
            }
            std::optional<Clock::time_point> wake = deadline;
            if (escape && (!wake || *escape < *wake))
            {
                wake = escape;
            }
            int waitMs = -1;
            if (wake)
            {
                const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*wake - now).count();
                waitMs = static_cast<int>(std::clamp<long long>(remaining, 0, 24 * 60 * 60 * 1000));
            }

            const int wakeFd = g_state.wakeRead;
            bool input = false;
            bool woken = false;
            const int ready = WaitForInput(_fd, wakeFd, waitMs, input, woken);
            if (ready < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                throw Error(std::string("cannot read the terminal: ") + std::strerror(errno));
            }
            if (ready == 0)
            {
                const Clock::time_point after = Clock::now();
                if (escape && after >= *escape)
                {
                    _decoder.Flush();
                    if (auto event = _decoder.Next())
                    {
                        return event;
                    }
                }
                if (deadline && after >= *deadline)
                {
                    return std::nullopt;
                }
                continue;
            }

            if (woken)
            {
                bool resized = false;
                bool resumed = false;
                char reason = 0;
                while (read(g_state.wakeRead, &reason, 1) == 1)
                {
                    resized = resized || reason == 'W';
                    resumed = resumed || reason == 'C';
                }
                if (resumed)
                {
                    // The shell may have changed the settings while the process was stopped.
                    if (_rawDepth > 0)
                    {
                        ApplyModes(RawModes(_original), TCSADRAIN);
                        WriteAll(_fd, kBracketedPasteOn);
                    }
                    return KeyEvent::Of(Key::Resume);
                }
                if (resized)
                {
                    return KeyEvent::Of(Key::Resize);
                }
            }

            if (input)
            {
                char buffer[256];
                const ssize_t got = read(_fd, buffer, sizeof(buffer));
                if (got < 0 && (errno == EINTR || errno == EAGAIN))
                {
                    continue;
                }
                if (got <= 0)
                {
                    _closed = true;
                    return KeyEvent::Of(Key::Closed);
                }
                _decoder.Feed(std::string_view(buffer, static_cast<std::size_t>(got)));
                detail::Wipe(buffer, sizeof(buffer));
                if (auto event = _decoder.Next())
                {
                    return event;
                }
            }
        }
    }

    void Write(std::string_view bytes) override
    {
        const std::lock_guard lock(_writeMutex);
        WriteAll(_fd, bytes);
    }

    TerminalSize Size() override
    {
        winsize size{};
        if (ioctl(_fd, TIOCGWINSZ, &size) == 0 && size.ws_col > 0 && size.ws_row > 0)
        {
            return { size.ws_col, size.ws_row };
        }
        TerminalSize result;
        if (const int columns = ParsePositive(detail::GetEnvironment("COLUMNS")); columns > 0)
        {
            result.columns = static_cast<std::uint16_t>(columns);
        }
        if (const int rows = ParsePositive(detail::GetEnvironment("LINES")); rows > 0)
        {
            result.rows = static_cast<std::uint16_t>(rows);
        }
        return result;
    }

    void EnterRawMode(RawKind kind) override
    {
        if (_rawDepth > 0)
        {
            ++_rawDepth;
            return;
        }
        const int owner = g_state.fd.load();
        if (owner >= 0 && owner != _fd)
        {
            throw Error("the terminal is already in use by another prompt");
        }

        termios original{};
        if (tcgetattr(_fd, &original) != 0)
        {
            throw Error(std::string("cannot read the terminal settings: ") + std::strerror(errno));
        }
        _original = original;
        // Backspace is whatever `stty erase` says; the other of DEL and ^H is Ctrl+Backspace.
        _decoder.SetErase(original.c_cc[VERASE] == '\x08' ? '\x08' : '\x7F');

        g_state.original = original;
        g_state.modesChanged = true;
        _rawDepth = 1;
        _rawKind = kind;
        UpdateActivation();
        if (!ApplyModes(RawModes(original), kind == RawKind::Secret ? TCSAFLUSH : TCSADRAIN))
        {
            const int error = errno;
            ApplyModes(original, TCSADRAIN);
            g_state.modesChanged = false;
            _rawDepth = 0;
            UpdateActivation();
            throw Error(std::string("cannot switch the terminal to raw mode: ") + std::strerror(error));
        }
        if (kind == RawKind::Secret)
        {
            _decoder.Reset(); // typeahead was discarded with the queue
        }
        WriteAll(_fd, kBracketedPasteOn);
    }

    void LeaveRawMode() noexcept override
    {
        if (_rawDepth == 0 || --_rawDepth > 0)
        {
            return;
        }
        WriteAll(_fd, kBracketedPasteOff);
        ApplyModes(_original, TCSADRAIN);
        g_state.modesChanged = false;
        if (_rawKind == RawKind::Secret)
        {
            _decoder.Reset(); // whatever was typed after the secret
        }
        UpdateActivation();
    }

    bool ReadCookedLine(bool echo, SecretSink& into) override
    {
        termios original{};
        if (tcgetattr(_fd, &original) != 0)
        {
            throw Error(std::string("cannot read the terminal settings: ") + std::strerror(errno));
        }
        termios modes = original;
        modes.c_lflag |= ICANON | ISIG;
        if (!echo)
        {
            modes.c_lflag &= ~static_cast<tcflag_t>(ECHO);
            modes.c_lflag |= ECHONL;
        }
        g_state.original = original;
        g_state.modesChanged = true;
        _cookedActive = true;
        UpdateActivation();
        ApplyModes(modes, echo ? TCSADRAIN : TCSAFLUSH);

        bool any = false;
        bool newline = false;
        char chunk[64];
        std::size_t used = 0;
        try
        {
            for (;;)
            {
                char c = 0;
                const ssize_t got = read(_fd, &c, 1);
                if (got < 0 && errno == EINTR)
                {
                    continue;
                }
                if (got <= 0)
                {
                    break;
                }
                if (c == '\n')
                {
                    newline = true;
                    break;
                }
                if (c == '\r')
                {
                    continue;
                }
                any = true;
                chunk[used++] = c;
                if (used == sizeof(chunk))
                {
                    into.Append(std::string_view(chunk, used));
                    used = 0;
                }
            }
            into.Append(std::string_view(chunk, used));
        }
        catch (...)
        {
            detail::Wipe(chunk, sizeof(chunk));
            RestoreCooked(original);
            throw;
        }
        detail::Wipe(chunk, sizeof(chunk));
        RestoreCooked(original);
        return any || newline;
    }

    bool SupportsVt() const noexcept override
    {
        return _vt;
    }

    bool CanSuspend() const noexcept override
    {
        if (IsHandler(SIGTSTP, SIG_IGN))
        {
            return false; // started without job control
        }
        // A session leader (`xterm -e pash`, `setsid pash`) has no shell to stop to: its process group is
        // orphaned, and the kernel discards SIGTSTP for it.
        const pid_t group = getpgrp();
        return group != getsid(0) && tcgetpgrp(_fd) == group;
    }

    void Suspend() override
    {
        if (!CanSuspend())
        {
            return;
        }
        const bool raw = _rawDepth > 0;
        if (raw)
        {
            WriteAll(_fd, kBracketedPasteOff);
            ApplyModes(_original, TCSADRAIN);
            g_state.modesChanged = false;
        }
        raise(SIGTSTP); // returns once the process is continued
        if (raw)
        {
            g_state.modesChanged = true;
            ApplyModes(RawModes(_original), TCSADRAIN);
            WriteAll(_fd, kBracketedPasteOn);
        }
    }

    void SetCursorVisible(bool visible) override
    {
        Write(visible ? kCursorShow : kCursorHide);
        _cursorHidden = !visible;
        UpdateActivation();
    }

private:
    bool ApplyModes(const termios& modes, int action) noexcept
    {
        while (tcsetattr(_fd, action, &modes) != 0)
        {
            if (errno != EINTR)
            {
                return false;
            }
        }
        // tcsetattr succeeds if any change was made: check that all of them were.
        termios check{};
        if (tcgetattr(_fd, &check) != 0)
        {
            return false;
        }
        return (check.c_lflag & kRawLocalFlags) == (modes.c_lflag & kRawLocalFlags) &&
               (check.c_iflag & kRawInputFlags) == (modes.c_iflag & kRawInputFlags);
    }

    void RestoreCooked(const termios& original) noexcept
    {
        ApplyModes(original, TCSADRAIN);
        g_state.modesChanged = _rawDepth > 0;
        if (_rawDepth > 0)
        {
            g_state.original = _original;
        }
        _cookedActive = false;
        UpdateActivation();
    }

    // Install or remove the restore handlers to match this terminal's state. Main thread only.
    void UpdateActivation() noexcept
    {
        const bool active = _rawDepth > 0 || _cursorHidden || _cookedActive;
        g_state.outputChanged = _rawDepth > 0 || _cursorHidden;
        if (active)
        {
            g_state.fd = _fd;
            if (!g_state.atExitRegistered)
            {
                g_state.atExitRegistered = std::atexit(RestoreAtExit) == 0;
            }
            for (std::size_t i = 0; i < kFatalSignalCount; ++i)
            {
                if (!g_state.fatalInstalled[i])
                {
                    g_state.fatalInstalled[i] = InstallOverDefault(kFatalSignals[i], OnFatalSignal);
                }
            }
        }
        else
        {
            for (std::size_t i = 0; i < kFatalSignalCount; ++i)
            {
                if (g_state.fatalInstalled[i])
                {
                    Uninstall(kFatalSignals[i], OnFatalSignal);
                    g_state.fatalInstalled[i] = false;
                }
            }
            if (g_state.fd.load() == _fd)
            {
                g_state.fd = -1;
            }
        }

        // Resizes and continuing after a stop only matter while keys are being read.
        if (_rawDepth > 0)
        {
            EnsureWakePipe();
            if (!g_state.winchInstalled)
            {
                g_state.winchInstalled = InstallOverDefault(SIGWINCH, OnWakeSignal);
            }
            if (!g_state.contInstalled)
            {
                g_state.contInstalled = InstallOverDefault(SIGCONT, OnWakeSignal);
            }
        }
        else
        {
            if (g_state.winchInstalled)
            {
                Uninstall(SIGWINCH, OnWakeSignal);
                g_state.winchInstalled = false;
            }
            if (g_state.contInstalled)
            {
                Uninstall(SIGCONT, OnWakeSignal);
                g_state.contInstalled = false;
            }
        }
    }

    int _fd;
    std::mutex _writeMutex;
    KeyDecoder _decoder;
    termios _original{};
    int _rawDepth = 0;
    RawKind _rawKind = RawKind::Editor;
    bool _cursorHidden = false;
    bool _cookedActive = false;
    bool _closed = false;
    bool _vt = true;
};

bool ContainsUtf8(std::string_view locale) noexcept
{
    std::string lower;
    for (const char c : locale)
    {
        if (c != '-')
        {
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return lower.find("utf8") != std::string::npos;
}

} // namespace

bool IsTty(Stream stream) noexcept
{
    switch (stream)
    {
    case Stream::In:
        return isatty(STDIN_FILENO) == 1;
    case Stream::Out:
        return isatty(STDOUT_FILENO) == 1;
    case Stream::Err:
        return isatty(STDERR_FILENO) == 1;
    }
    return false;
}

void InitializeTerminal() noexcept
{
    // POSIX terminals already speak UTF-8 and ANSI escapes.
}

std::unique_ptr<Terminal> OpenControllingTerminal()
{
    const int fd = open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
    if (fd < 0)
    {
        return nullptr;
    }
    if (isatty(fd) != 1)
    {
        close(fd);
        return nullptr;
    }
    return std::make_unique<PosixTerminal>(fd);
}

std::string_view TerminalUnavailableReason() noexcept
{
    return {};
}

void RestoreTerminal() noexcept
{
    RestoreSignalSafe();
}

namespace detail
{

std::optional<std::string> GetEnvironment(const char* name)
{
    const char* value = std::getenv(name);
    if (!value)
    {
        return std::nullopt;
    }
    return std::string(value);
}

bool UnicodeOutput()
{
    for (const char* name : { "LC_ALL", "LC_CTYPE", "LANG" })
    {
        const auto value = GetEnvironment(name);
        if (value && !value->empty())
        {
            return ContainsUtf8(*value);
        }
    }
    return false;
}

std::tm LocalTime(std::time_t time) noexcept
{
    std::tm result{};
    localtime_r(&time, &result);
    return result;
}

} // namespace detail

} // namespace pash::console

#endif // defined(PASH_PLATFORM_POSIX)
