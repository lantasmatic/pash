// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "platform/Platform.h"
#include "platform/WindowsText.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>

#include <cerrno>
#include <cstdlib>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <io.h>
#include <objbase.h>
#include <shlobj.h>

namespace pash::shell::platform
{

void DetachUpdater(SpawnSpec& spec)
{
    spec.argv.push_back(std::to_string(GetCurrentProcessId()));
    spec.detached = true;
}

std::filesystem::path ExecutablePath()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
        {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                    "GetModuleFileNameW failed");
        }
        if (length < buffer.size())
        {
            buffer.resize(length);
            return std::filesystem::path(buffer);
        }
        buffer.resize(buffer.size() * 2); // truncated: retry with a larger buffer
    }
}

void HardenProcess() noexcept
{
    // Resolve DLL dependencies only from the application directory and System32, never the current directory.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

TrustVerdict CheckPluginTrust(const std::filesystem::path& file, const std::filesystem::path& root)
{
    const std::filesystem::path relative = file.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..")
    {
        return { false, "resolves outside the plugin directory" };
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error))
    {
        return { false, "not a regular file" };
    }
    // ACL-based ownership checks are not implemented on Windows yet (ARCHITECTURE.md §9.7).
    return { true, {} };
}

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

void SetEnvironment(const char* name, const char* value)
{
    if (_putenv_s(name, value) != 0)
    {
        throw std::runtime_error("_putenv_s failed");
    }
}

std::optional<std::filesystem::path> UserHome(const EnvironmentLookup& env)
{
    if (const auto profile = env("USERPROFILE"); profile && !profile->empty())
    {
        const std::filesystem::path path(detail::Widen(*profile));
        if (path.is_absolute())
        {
            return path;
        }
    }
    PWSTR folder = nullptr;
    std::optional<std::filesystem::path> result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DEFAULT, nullptr, &folder)) && folder)
    {
        result = folder;
    }
    CoTaskMemFree(folder);
    return result;
}

std::optional<std::filesystem::path> DefaultDataHome(const EnvironmentLookup& env)
{
    PWSTR folder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &folder)) && folder)
    {
        std::filesystem::path result = std::filesystem::path(folder) / L"pash";
        CoTaskMemFree(folder);
        return result;
    }
    CoTaskMemFree(folder);
    if (const auto appData = env("APPDATA"); appData && !appData->empty())
    {
        return std::filesystem::path(detail::Widen(*appData)) / L"pash";
    }
    return std::nullopt;
}

void RemoveTree(const std::filesystem::path& directory)
{
    std::error_code error;
    for (auto it = std::filesystem::recursive_directory_iterator(directory, error);
         !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
    {
        const DWORD attributes = GetFileAttributesW(it->path().c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0)
        {
            SetFileAttributesW(it->path().c_str(), attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
        }
    }
    error.clear();
    std::filesystem::remove_all(directory, error);
    if (error)
    {
        throw core::IoError("cannot remove '" + detail::Narrow(directory.native()) + "'", error);
    }
}

bool CreatePrivateDirectory(const std::filesystem::path& directory)
{
    // The new directory inherits the ACL of its parent, which under %APPDATA% admits only the user.
    if (CreateDirectoryW(directory.c_str(), nullptr))
    {
        return true;
    }
    const DWORD error = GetLastError();
    std::error_code ignored;
    if (error == ERROR_ALREADY_EXISTS && std::filesystem::is_directory(directory, ignored))
    {
        return false;
    }
    throw core::IoError("cannot create the directory '" + directory.string() + "'",
                        std::error_code(static_cast<int>(error), std::system_category()));
}

bool ReadLineFromFd(int fd, console::SecretSink& out)
{
    out.Clear();
    bool any = false;
    bool lineFeed = false;
    char c = 0;
    for (;;)
    {
        const int n = _read(fd, &c, 1);
        if (n < 0)
        {
            const int error = errno;
            algo::SecureWipe(&c, sizeof c);
            out.Clear();
            throw core::IoError("cannot read file descriptor " + std::to_string(fd),
                                std::error_code(error, std::generic_category()));
        }
        if (n == 0)
        {
            break;
        }
        if (c == '\n')
        {
            lineFeed = true;
            break;
        }
        any = true;
        out.Append(std::string_view(&c, 1));
    }
    algo::SecureWipe(&c, sizeof c);
    if (!out.Empty() && out.View().back() == '\r')
    {
        out.Truncate(out.Size() - 1);
    }
    return any || lineFeed;
}

std::string HostName()
{
    wchar_t buffer[256] = {};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    if (!GetComputerNameExW(ComputerNameDnsHostname, buffer, &size))
    {
        return {};
    }
    return detail::Narrow(std::wstring_view(buffer, size));
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_WINDOWS)
