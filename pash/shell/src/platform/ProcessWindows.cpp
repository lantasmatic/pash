// Process spawning on Windows. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "platform/Platform.h"
#include "platform/WindowsText.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace pash::shell::platform
{

namespace
{

/**
 * @brief A kernel handle, closed on destruction.
 */
class Handle
{
public:
    Handle() noexcept = default;

    explicit Handle(HANDLE handle) noexcept : _handle(handle)
    {
    }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    ~Handle()
    {
        Close();
    }

    HANDLE Get() const noexcept
    {
        return _handle;
    }

    bool Valid() const noexcept
    {
        return _handle && _handle != INVALID_HANDLE_VALUE;
    }

    void Reset(HANDLE handle) noexcept
    {
        Close();
        _handle = handle;
    }

    void Close() noexcept
    {
        if (Valid())
        {
            CloseHandle(_handle);
        }
        _handle = nullptr;
    }

private:
    HANDLE _handle = nullptr;
};

std::error_code ErrorCode(DWORD error) noexcept
{
    return { static_cast<int>(error), std::system_category() };
}

/**
 * @brief Quote one argument so that CommandLineToArgvW and the C runtime read it back exactly.
 */
std::wstring QuoteArgument(const std::wstring& argument)
{
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
    {
        return argument;
    }
    std::wstring quoted = L"\"";
    for (auto it = argument.begin();; ++it)
    {
        std::size_t backslashes = 0;
        while (it != argument.end() && *it == L'\\')
        {
            ++it;
            ++backslashes;
        }
        if (it == argument.end())
        {
            quoted.append(backslashes * 2, L'\\'); // before the closing quote, every backslash is doubled
            break;
        }
        if (*it == L'"')
        {
            quoted.append(backslashes * 2 + 1, L'\\');
        }
        else
        {
            quoted.append(backslashes, L'\\');
        }
        quoted.push_back(*it);
    }
    quoted.push_back(L'"');
    return quoted;
}

bool IsExecutableExtension(const std::filesystem::path& file)
{
    const std::wstring extension = file.extension().wstring();
    return CompareStringOrdinal(extension.c_str(), -1, L".exe", -1, TRUE) == CSTR_EQUAL ||
           CompareStringOrdinal(extension.c_str(), -1, L".com", -1, TRUE) == CSTR_EQUAL;
}

/**
 * @brief Find a program in PATH. Unlike CreateProcess's own search, never looks in the current directory, and never
 * picks a .bat or .cmd file, which would run through cmd.exe.
 */
std::wstring FindProgramOrThrow(const std::string& name)
{
    const std::filesystem::path program(detail::Widen(name));
    if (program.has_parent_path() || program.has_root_name())
    {
        return program.wstring();
    }

    const DWORD length = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::wstring path(length, L'\0');
    if (length > 0)
    {
        path.resize(GetEnvironmentVariableW(L"PATH", path.data(), length));
    }

    std::error_code ignored;
    std::size_t start = 0;
    while (start <= path.size())
    {
        const std::size_t end = std::min(path.find(L';', start), path.size());
        std::wstring directory = path.substr(start, end - start);
        start = end + 1;
        std::erase(directory, L'"');
        if (directory.empty())
        {
            continue;
        }
        const std::filesystem::path base = std::filesystem::path(directory) / program;
        if (program.has_extension())
        {
            if (IsExecutableExtension(base) && std::filesystem::is_regular_file(base, ignored))
            {
                return base.wstring();
            }
            continue;
        }
        for (const wchar_t* extension : { L".exe", L".com" })
        {
            std::filesystem::path candidate = base;
            candidate += extension;
            if (std::filesystem::is_regular_file(candidate, ignored))
            {
                return candidate.wstring();
            }
        }
    }
    throw core::IoError("cannot run '" + name + "'", ErrorCode(ERROR_FILE_NOT_FOUND));
}

bool SameName(std::wstring_view a, std::wstring_view b)
{
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) ==
           CSTR_EQUAL;
}

/**
 * @brief pash's environment without the removed variables and with the overrides applied, as a
 * CREATE_UNICODE_ENVIRONMENT block.
 */
std::vector<wchar_t> BuildEnvironment(const std::vector<std::pair<std::string, std::string>>& overrides,
                                      const std::vector<std::string>& removed)
{
    std::vector<std::wstring> names;
    std::vector<std::wstring> entries;
    for (const auto& [key, value] : overrides)
    {
        names.push_back(detail::Widen(key));
        entries.push_back(names.back() + L"=" + detail::Widen(value));
    }
    for (const std::string& name : removed)
    {
        names.push_back(detail::Widen(name));
    }

    std::vector<std::wstring> inherited;
    if (LPWCH block = GetEnvironmentStringsW())
    {
        for (const wchar_t* entry = block; *entry; entry += wcslen(entry) + 1)
        {
            const std::wstring_view text(entry);
            // Names such as "=C:" start with '=': look for the separator after the first character.
            const std::wstring_view name = text.substr(0, text.find(L'=', 1));
            if (std::none_of(names.begin(), names.end(), [&](const std::wstring& n) { return SameName(n, name); }))
            {
                inherited.emplace_back(text);
            }
        }
        FreeEnvironmentStringsW(block);
    }

    std::vector<wchar_t> result;
    for (const auto* list : { &inherited, &entries })
    {
        for (const std::wstring& entry : *list)
        {
            result.insert(result.end(), entry.begin(), entry.end());
            result.push_back(L'\0');
        }
    }
    result.push_back(L'\0');
    if (result.size() == 1)
    {
        result.push_back(L'\0'); // an empty block is two NULs
    }
    return result;
}

HANDLE OpenNullDevice()
{
    SECURITY_ATTRIBUTES inheritable{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    return CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable,
                       OPEN_EXISTING, 0, nullptr);
}

/**
 * @brief A pipe whose parent end is not inheritable.
 */
void MakePipe(Handle& readEnd, Handle& writeEnd, bool childReads)
{
    SECURITY_ATTRIBUTES inheritable{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE read = nullptr;
    HANDLE write = nullptr;
    if (!CreatePipe(&read, &write, &inheritable, 0))
    {
        throw core::IoError("cannot create a pipe", ErrorCode(GetLastError()));
    }
    readEnd.Reset(read);
    writeEnd.Reset(write);
    SetHandleInformation(childReads ? write : read, HANDLE_FLAG_INHERIT, 0);
}

/**
 * @brief An inheritable duplicate of one of pash's standard handles, or nothing if there is none.
 */
HANDLE InheritableStandardHandle(DWORD which)
{
    const HANDLE source = GetStdHandle(which);
    if (!source || source == INVALID_HANDLE_VALUE)
    {
        return nullptr;
    }
    HANDLE copy = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS))
    {
        return nullptr;
    }
    return copy;
}

void WriteAll(HANDLE handle, std::string_view data)
{
    while (!data.empty())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(data.size(), 1u << 20));
        DWORD written = 0;
        if (!WriteFile(handle, data.data(), chunk, &written, nullptr))
        {
            return; // the child stopped reading; its exit status tells the rest
        }
        data.remove_prefix(written);
    }
}

bool ReadAll(HANDLE handle, console::SecretSink& out, std::size_t limit)
{
    std::array<char, 4096> buffer{};
    bool truncated = false;
    for (;;)
    {
        DWORD n = 0;
        if (!ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &n, nullptr) || n == 0)
        {
            break; // ERROR_BROKEN_PIPE: the child closed its end
        }
        const std::size_t room = limit - std::min(limit, out.Size());
        const std::size_t keep = std::min<std::size_t>(room, n);
        truncated = truncated || keep < n;
        out.Append(std::string_view(buffer.data(), keep));
    }
    algo::SecureWipe(buffer.data(), buffer.size());
    return truncated;
}

std::atomic<bool> g_interrupted{ false };

BOOL WINAPI OnInterrupt(DWORD event) noexcept
{
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT)
    {
        g_interrupted = true;
        return TRUE; // handled: the child, which shares the console, gets its own event
    }
    return FALSE;
}

/**
 * @brief While it lives, Ctrl-C and Ctrl-Break only set a flag. A handler routine, unlike
 * SetConsoleCtrlHandler(nullptr, TRUE), is not inherited, so the child still stops on Ctrl-C.
 */
class CatchInterrupts
{
public:
    CatchInterrupts() noexcept
    {
        g_interrupted = false;
        _installed = SetConsoleCtrlHandler(&OnInterrupt, TRUE) != FALSE;
    }

    CatchInterrupts(const CatchInterrupts&) = delete;
    CatchInterrupts& operator=(const CatchInterrupts&) = delete;

    ~CatchInterrupts()
    {
        if (_installed)
        {
            SetConsoleCtrlHandler(&OnInterrupt, FALSE);
        }
    }

    static bool Caught() noexcept
    {
        return g_interrupted;
    }

private:
    bool _installed = false;
};

/// The exit code of a console program that Ctrl-C ended (STATUS_CONTROL_C_EXIT).
constexpr DWORD kControlCExit = 0xC000013AUL;

/**
 * @brief Releases a process-thread attribute list.
 */
class AttributeList
{
public:
    explicit AttributeList(std::vector<HANDLE>& handles)
    {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        _storage.resize(size);
        _list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(_storage.data());
        if (!InitializeProcThreadAttributeList(_list, 1, 0, &size))
        {
            throw core::IoError("cannot prepare the child process", ErrorCode(GetLastError()));
        }
        _ready = true;
        // Only these handles reach the child, whatever else pash has made inheritable.
        if (!UpdateProcThreadAttribute(_list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(),
                                       handles.size() * sizeof(HANDLE), nullptr, nullptr))
        {
            throw core::IoError("cannot prepare the child process", ErrorCode(GetLastError()));
        }
    }

    AttributeList(const AttributeList&) = delete;
    AttributeList& operator=(const AttributeList&) = delete;

    ~AttributeList()
    {
        if (_ready)
        {
            DeleteProcThreadAttributeList(_list);
        }
    }

    LPPROC_THREAD_ATTRIBUTE_LIST Get() const noexcept
    {
        return _list;
    }

private:
    std::vector<std::byte> _storage;
    LPPROC_THREAD_ATTRIBUTE_LIST _list = nullptr;
    bool _ready = false;
};

} // namespace

std::optional<std::filesystem::path> FindProgram(std::string_view name)
{
    try
    {
        std::filesystem::path program(FindProgramOrThrow(std::string(name)));
        std::error_code ignored;
        if (std::filesystem::is_regular_file(program, ignored))
        {
            return program;
        }
    }
    catch (const std::exception&)
    {
        // not found, or not valid UTF-8
    }
    return std::nullopt;
}

bool Daemonize() noexcept
{
    return true; // Spawn() with SpawnSpec::detached already let the child go
}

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
    if (spec.foreground && spec.detached)
    {
        throw std::invalid_argument("Spawn: a child cannot be both in the foreground and detached");
    }

    const std::wstring application = FindProgramOrThrow(spec.argv.front());
    std::wstring commandLine;
    for (const std::string& argument : spec.argv)
    {
        if (!commandLine.empty())
        {
            commandLine.push_back(L' ');
        }
        commandLine += QuoteArgument(detail::Widen(argument));
    }

    Handle null(OpenNullDevice());
    if (!null.Valid())
    {
        throw core::IoError("cannot open the null device", ErrorCode(GetLastError()));
    }

    Handle inRead, inWrite, outRead, outWrite, outCopy, errCopy;
    if (spec.input)
    {
        MakePipe(inRead, inWrite, true);
    }
    if (spec.output)
    {
        MakePipe(outRead, outWrite, false);
    }
    else if (spec.stdoutMode == ChildStream::Inherit)
    {
        outCopy.Reset(InheritableStandardHandle(STD_OUTPUT_HANDLE));
    }
    if (spec.stderrMode == ChildStream::Inherit)
    {
        errCopy.Reset(InheritableStandardHandle(STD_ERROR_HANDLE));
    }

    const HANDLE childIn = spec.input ? inRead.Get() : null.Get();
    const HANDLE childOut = spec.output ? outWrite.Get() : (outCopy.Valid() ? outCopy.Get() : null.Get());
    const HANDLE childErr = errCopy.Valid() ? errCopy.Get() : null.Get();

    std::vector<HANDLE> handles{ childIn, childOut, childErr };
    std::sort(handles.begin(), handles.end());
    handles.erase(std::unique(handles.begin(), handles.end()), handles.end());
    const AttributeList attributes(handles);

    STARTUPINFOEXW startup = {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childIn;
    startup.StartupInfo.hStdOutput = childOut;
    startup.StartupInfo.hStdError = childErr;
    startup.lpAttributeList = attributes.Get();

    std::vector<wchar_t> environment = BuildEnvironment(spec.environment, spec.unsetEnvironment);
    std::optional<CatchInterrupts> interrupts;
    if (spec.foreground)
    {
        interrupts.emplace();
    }
    PROCESS_INFORMATION info = {};
    DWORD creation = CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
    if (spec.detached)
    {
        creation |= DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP;
    }
    const BOOL started = CreateProcessW(application.c_str(), commandLine.data(), nullptr, nullptr, TRUE, creation,
                                        environment.data(), nullptr, &startup.StartupInfo, &info);
    const DWORD error = GetLastError();
    inRead.Close();
    outWrite.Close();
    outCopy.Close();
    errCopy.Close();
    null.Close();
    if (!started)
    {
        throw core::IoError("cannot run '" + spec.argv.front() + "'", ErrorCode(error));
    }
    const Handle process(info.hProcess);
    const Handle thread(info.hThread);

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

    if (spec.detached)
    {
        result.exitCode = 0; // it runs on its own
        return result;
    }

    WaitForSingleObject(process.Get(), INFINITE);
    DWORD code = 0;
    if (GetExitCodeProcess(process.Get(), &code))
    {
        result.exitCode = static_cast<int>(code);
    }
    result.interrupted = interrupts && (CatchInterrupts::Caught() || code == kControlCExit);
    return result;
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_WINDOWS)
