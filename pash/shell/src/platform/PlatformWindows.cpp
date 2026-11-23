// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "platform/Platform.h"

#include <cstdlib>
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

namespace pash::shell::platform
{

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

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_WINDOWS)
