// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "pash/console/Error.h"
#include "pash/console/KeyDecoder.h"
#include "pash/console/Secret.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "../Platform.h"
#include "../Wipe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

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

constexpr DWORD kRawInputOff = ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT;
constexpr DWORD kRawInputOn = ENABLE_WINDOW_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT;

// Shared with the console control handler, which Windows runs on a thread of its own when the window is closed or
// Ctrl-C arrives outside raw mode.
struct ControlState
{
    std::atomic<HANDLE> in{ nullptr };
    std::atomic<HANDLE> out{ nullptr };
    std::atomic<bool> inputChanged{ false };
    std::atomic<bool> outputChanged{ false };
    std::atomic<DWORD> originalIn{ 0 };
    std::atomic<DWORD> originalOut{ 0 };
    std::atomic<bool> handlerInstalled{ false };
};

ControlState g_state;

void RestoreState() noexcept
{
    const HANDLE out = g_state.out.load();
    const HANDLE in = g_state.in.load();
    if (out && g_state.outputChanged.load())
    {
        static constexpr wchar_t kReset[] = L"\x1b[?2004l\x1b[?25h";
        DWORD written = 0;
        WriteConsoleW(out, kReset, static_cast<DWORD>(std::size(kReset) - 1), &written, nullptr);
    }
    if (in && g_state.inputChanged.load())
    {
        SetConsoleMode(in, g_state.originalIn.load());
    }
}

BOOL WINAPI OnControl(DWORD)
{
    RestoreState();
    return FALSE; // let the next handler (by default: end the process) run
}

void RestoreAtExit()
{
    RestoreState();
}

std::wstring Widen(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(std::max(length, 0)), L'\0');
    if (length > 0)
    {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    }
    return wide;
}

bool IsPtyPipe(HANDLE handle) noexcept
{
    if (handle == INVALID_HANDLE_VALUE || handle == nullptr || GetFileType(handle) != FILE_TYPE_PIPE)
    {
        return false;
    }
    // MSYS2 and Cygwin terminals without ConPTY connect programs to named pipes such as
    // \msys-1888ae32e00d56aa-pty0-from-master. A Windows console created behind them is hidden.
    alignas(FILE_NAME_INFO) char buffer[sizeof(FILE_NAME_INFO) + MAX_PATH * sizeof(wchar_t)] = {};
    auto* info = reinterpret_cast<FILE_NAME_INFO*>(buffer);
    if (!GetFileInformationByHandleEx(handle, FileNameInfo, info, sizeof(buffer) - sizeof(wchar_t)))
    {
        return false;
    }
    const std::wstring_view name(info->FileName, info->FileNameLength / sizeof(wchar_t));
    return (name.find(L"msys-") != std::wstring_view::npos || name.find(L"cygwin-") != std::wstring_view::npos) &&
           name.find(L"-pty") != std::wstring_view::npos;
}

bool InMsysPty() noexcept
{
    return IsPtyPipe(GetStdHandle(STD_INPUT_HANDLE)) || IsPtyPipe(GetStdHandle(STD_OUTPUT_HANDLE)) ||
           IsPtyPipe(GetStdHandle(STD_ERROR_HANDLE));
}

class WindowsTerminal final : public Terminal
{
public:
    WindowsTerminal(HANDLE in, HANDLE out) : _in(in), _out(out)
    {
        // Virtual terminal input (Windows 10 1809 and later) makes the console send xterm key sequences, so the
        // same decoder serves every platform.
        DWORD inMode = 0;
        DWORD outMode = 0;
        _vt = GetConsoleMode(_in, &inMode) && GetConsoleMode(_out, &outMode) &&
              SetConsoleMode(_in, inMode | ENABLE_VIRTUAL_TERMINAL_INPUT) &&
              SetConsoleMode(_out, outMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        SetConsoleMode(_in, inMode);
        SetConsoleMode(_out, outMode);
    }

    ~WindowsTerminal() override
    {
        if (_rawDepth > 0)
        {
            _rawDepth = 1;
            LeaveRawMode();
        }
        if (_cursorHidden)
        {
            WriteRaw(kCursorShow);
            _cursorHidden = false;
            UpdateState();
        }
        CloseHandle(_in);
        CloseHandle(_out);
    }

    WindowsTerminal(const WindowsTerminal&) = delete;
    WindowsTerminal& operator=(const WindowsTerminal&) = delete;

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
            DWORD waitMs = INFINITE;
            if (wake)
            {
                const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*wake - now).count();
                waitMs = static_cast<DWORD>(std::clamp<long long>(remaining, 0, 24LL * 60 * 60 * 1000));
            }

            // The handle is also signalled by focus, mouse and menu events, so loop until a key or the deadline.
            const DWORD waited = WaitForSingleObject(_in, waitMs);
            if (waited == WAIT_TIMEOUT)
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
            if (waited != WAIT_OBJECT_0)
            {
                _closed = true;
                return KeyEvent::Of(Key::Closed);
            }

            INPUT_RECORD records[64];
            DWORD count = 0;
            if (!ReadConsoleInputW(_in, records, static_cast<DWORD>(std::size(records)), &count))
            {
                _closed = true;
                return KeyEvent::Of(Key::Closed);
            }
            bool resized = false;
            std::string bytes;
            bytes.reserve(static_cast<std::size_t>(count) * 4 + 16); // a UTF-16 unit is at most 3 bytes of UTF-8
            for (DWORD i = 0; i < count; ++i)
            {
                const INPUT_RECORD& record = records[i];
                if (record.EventType == WINDOW_BUFFER_SIZE_EVENT)
                {
                    resized = true;
                    continue;
                }
                if (record.EventType != KEY_EVENT)
                {
                    continue;
                }
                const KEY_EVENT_RECORD& key = record.Event.KeyEvent;
                const wchar_t ch = key.uChar.UnicodeChar;
                const bool ctrl = (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
                if (ch == 0)
                {
                    if (key.bKeyDown && ctrl && key.wVirtualKeyCode == VK_SPACE)
                    {
                        bytes += '\0'; // Ctrl+Space
                    }
                    continue; // modifier keys and keys the console already turned into sequences
                }
                // Alt+Numpad and some input methods deliver the character on key-up.
                if (!key.bKeyDown && key.wVirtualKeyCode != VK_MENU)
                {
                    continue;
                }
                for (WORD repeat = std::max<WORD>(key.wRepeatCount, 1); repeat > 0; --repeat)
                {
                    AppendUtf16(bytes, ch);
                }
            }
            detail::Wipe(records, sizeof(records));
            if (!bytes.empty())
            {
                _decoder.Feed(bytes);
            }
            detail::WipeString(bytes);
            if (resized)
            {
                return KeyEvent::Of(Key::Resize);
            }
            if (auto event = _decoder.Next())
            {
                return event;
            }
        }
    }

    void Write(std::string_view bytes) override
    {
        const std::lock_guard lock(_writeMutex);
        WriteRaw(bytes);
    }

    TerminalSize Size() override
    {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (GetConsoleScreenBufferInfo(_out, &info) && info.dwSize.X > 0)
        {
            // conhost wraps at the buffer width, which may exceed the window.
            const int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
            return { static_cast<std::uint16_t>(info.dwSize.X), static_cast<std::uint16_t>(std::max(rows, 1)) };
        }
        return {};
    }

    void EnterRawMode(RawKind kind) override
    {
        if (_rawDepth > 0)
        {
            ++_rawDepth;
            return;
        }
        if (!GetConsoleMode(_in, &_originalIn) || !GetConsoleMode(_out, &_originalOut))
        {
            throw Error("cannot read the console mode");
        }
        g_state.originalIn = _originalIn;
        g_state.originalOut = _originalOut;
        g_state.in = _in;
        g_state.out = _out;
        g_state.inputChanged = true;
        if (!SetConsoleMode(_in, (_originalIn & ~kRawInputOff) | kRawInputOn))
        {
            g_state.inputChanged = false;
            throw Error("cannot switch the console to raw mode");
        }
        SetConsoleMode(_out, _originalOut | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        _rawDepth = 1;
        _rawKind = kind;
        if (kind == RawKind::Secret)
        {
            FlushConsoleInputBuffer(_in); // typeahead
            _decoder.Reset();
        }
        UpdateState();
        WriteRaw(kBracketedPasteOn);
    }

    void LeaveRawMode() noexcept override
    {
        if (_rawDepth == 0 || --_rawDepth > 0)
        {
            return;
        }
        WriteRaw(kBracketedPasteOff);
        SetConsoleMode(_in, _originalIn);
        SetConsoleMode(_out, _originalOut);
        g_state.inputChanged = false;
        if (_rawKind == RawKind::Secret)
        {
            _decoder.Reset();
        }
        _highSurrogate = 0;
        UpdateState();
    }

    bool ReadCookedLine(bool echo, SecretSink& into) override
    {
        DWORD original = 0;
        if (!GetConsoleMode(_in, &original))
        {
            throw Error("cannot read the console mode");
        }
        DWORD mode = (original & ~(ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_ECHO_INPUT)) | ENABLE_LINE_INPUT |
                     ENABLE_PROCESSED_INPUT;
        if (echo)
        {
            mode |= ENABLE_ECHO_INPUT;
        }
        g_state.in = _in;
        g_state.originalIn = original;
        g_state.inputChanged = true;
        SetConsoleMode(_in, mode);

        bool any = false;
        bool newline = false;
        wchar_t buffer[128];
        std::string bytes;
        bytes.reserve(4 * std::size(buffer));
        try
        {
            while (!newline)
            {
                DWORD got = 0;
                if (!ReadConsoleW(_in, buffer, static_cast<DWORD>(std::size(buffer)), &got, nullptr) || got == 0)
                {
                    break;
                }
                for (DWORD i = 0; i < got; ++i)
                {
                    if (buffer[i] == L'\n')
                    {
                        newline = true;
                        break;
                    }
                    if (buffer[i] != L'\r')
                    {
                        AppendUtf16(bytes, buffer[i]);
                        any = true;
                    }
                }
                into.Append(bytes);
                detail::Wipe(bytes.data(), bytes.size());
                bytes.clear();
            }
        }
        catch (...)
        {
            detail::Wipe(buffer, sizeof(buffer));
            detail::WipeString(bytes);
            SetConsoleMode(_in, original);
            g_state.inputChanged = _rawDepth > 0;
            throw;
        }
        detail::Wipe(buffer, sizeof(buffer));
        detail::WipeString(bytes);
        _highSurrogate = 0;
        SetConsoleMode(_in, original);
        g_state.inputChanged = _rawDepth > 0;
        if (!echo)
        {
            WriteRaw("\r\n"); // the line break was not echoed either
        }
        return any || newline;
    }

    bool SupportsVt() const noexcept override
    {
        return _vt;
    }

    bool CanSuspend() const noexcept override
    {
        return false;
    }

    void Suspend() override
    {
    }

    void SetCursorVisible(bool visible) override
    {
        Write(visible ? kCursorShow : kCursorHide);
        _cursorHidden = !visible;
        UpdateState();
    }

private:
    void WriteRaw(std::string_view bytes) noexcept
    {
        try
        {
            const std::wstring wide = Widen(bytes);
            std::size_t offset = 0;
            while (offset < wide.size())
            {
                std::size_t chunk = std::min<std::size_t>(wide.size() - offset, 8192);
                // Never split a surrogate pair between two writes.
                if (offset + chunk < wide.size() && IS_HIGH_SURROGATE(wide[offset + chunk - 1]))
                {
                    --chunk;
                }
                DWORD written = 0;
                if (!WriteConsoleW(_out, wide.data() + offset, static_cast<DWORD>(chunk), &written, nullptr) ||
                    written == 0)
                {
                    return;
                }
                offset += written;
            }
        }
        catch (...)
        {
            // Out of memory while converting: nothing sensible to report on a terminal write.
        }
    }

    void AppendUtf16(std::string& bytes, wchar_t unit)
    {
        if (IS_HIGH_SURROGATE(unit))
        {
            if (_highSurrogate)
            {
                AppendUtf8(bytes, kReplacementCharacter);
            }
            _highSurrogate = unit;
            return;
        }
        if (IS_LOW_SURROGATE(unit))
        {
            if (_highSurrogate)
            {
                const char32_t codepoint = 0x10000 + ((static_cast<char32_t>(_highSurrogate) - 0xD800) << 10) +
                                           (static_cast<char32_t>(unit) - 0xDC00);
                _highSurrogate = 0;
                AppendUtf8(bytes, codepoint);
            }
            else
            {
                AppendUtf8(bytes, kReplacementCharacter);
            }
            return;
        }
        if (_highSurrogate)
        {
            AppendUtf8(bytes, kReplacementCharacter);
            _highSurrogate = 0;
        }
        AppendUtf8(bytes, static_cast<char32_t>(unit));
    }

    void UpdateState() noexcept
    {
        g_state.out = _out;
        g_state.outputChanged = _rawDepth > 0 || _cursorHidden;
        if ((_rawDepth > 0 || _cursorHidden) && !g_state.handlerInstalled.exchange(true))
        {
            SetConsoleCtrlHandler(OnControl, TRUE);
            std::atexit(RestoreAtExit);
        }
    }

    HANDLE _in;
    HANDLE _out;
    std::mutex _writeMutex;
    KeyDecoder _decoder;
    DWORD _originalIn = 0;
    DWORD _originalOut = 0;
    int _rawDepth = 0;
    RawKind _rawKind = RawKind::Editor;
    wchar_t _highSurrogate = 0;
    bool _cursorHidden = false;
    bool _closed = false;
    bool _vt = false;
};

HANDLE HandleOf(Stream stream) noexcept
{
    switch (stream)
    {
    case Stream::In:
        return GetStdHandle(STD_INPUT_HANDLE);
    case Stream::Out:
        return GetStdHandle(STD_OUTPUT_HANDLE);
    case Stream::Err:
        return GetStdHandle(STD_ERROR_HANDLE);
    }
    return INVALID_HANDLE_VALUE;
}

void EnableVirtualTerminal(HANDLE handle) noexcept
{
    DWORD mode = 0;
    if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode))
    {
        SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}

HANDLE OpenConsoleHandle(const wchar_t* name) noexcept
{
    return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                       0, nullptr);
}

} // namespace

bool IsTty(Stream stream) noexcept
{
    HANDLE handle = HandleOf(stream);
    DWORD mode = 0;
    // GetConsoleMode only succeeds on console handles; files and pipes fail.
    return handle != INVALID_HANDLE_VALUE && handle != nullptr && GetConsoleMode(handle, &mode) != 0;
}

void InitializeTerminal() noexcept
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    EnableVirtualTerminal(GetStdHandle(STD_OUTPUT_HANDLE));
    EnableVirtualTerminal(GetStdHandle(STD_ERROR_HANDLE));
}

std::unique_ptr<Terminal> OpenControllingTerminal()
{
    if (InMsysPty())
    {
        return nullptr;
    }
    HANDLE in = OpenConsoleHandle(L"CONIN$");
    HANDLE out = OpenConsoleHandle(L"CONOUT$");
    DWORD mode = 0;
    if (in == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE || !GetConsoleMode(in, &mode) ||
        !GetConsoleMode(out, &mode))
    {
        if (in != INVALID_HANDLE_VALUE)
        {
            CloseHandle(in);
        }
        if (out != INVALID_HANDLE_VALUE)
        {
            CloseHandle(out);
        }
        return nullptr;
    }
    return std::make_unique<WindowsTerminal>(in, out);
}

std::string_view TerminalUnavailableReason() noexcept
{
    if (InMsysPty())
    {
        return "this MSYS or Cygwin terminal has no Windows console; run pash through winpty, or use Windows Terminal";
    }
    return {};
}

void RestoreTerminal() noexcept
{
    RestoreState();
}

namespace detail
{

std::optional<std::string> GetEnvironment(const char* name)
{
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || !value)
    {
        return std::nullopt;
    }
    std::string result(value);
    std::free(value);
    return result;
}

bool UnicodeOutput()
{
    return true; // InitializeTerminal() switches the console to UTF-8
}

std::tm LocalTime(std::time_t time) noexcept
{
    std::tm result{};
    localtime_s(&result, &time);
    return result;
}

} // namespace detail

} // namespace pash::console

#endif // defined(PASH_PLATFORM_WINDOWS)
