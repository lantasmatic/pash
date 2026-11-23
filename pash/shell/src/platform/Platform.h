/**
 * @file Platform.h
 * @brief Operating system services used by the shell. Implemented per platform.
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace pash::shell::platform
{

/// Separator of directory lists in environment variables such as PASH_PLUGIN_PATH.
#ifdef PASH_PLATFORM_WINDOWS
inline constexpr char kPathListSeparator = ';';
#else
inline constexpr char kPathListSeparator = ':';
#endif

/**
 * @brief The absolute path of the running executable.
 * @details Comes from /proc/self/exe, _NSGetExecutablePath or GetModuleFileNameW, never from argv[0] or the current
 * directory (ARCHITECTURE.md §9.7).
 * @throws std::exception If the path cannot be determined.
 */
std::filesystem::path ExecutablePath();

/**
 * @brief Process hardening done once at startup (ARCHITECTURE.md §5.8).
 * @details POSIX: no core dumps, not dumpable (Linux), umask 077. Windows: hardened DLL search order.
 */
void HardenProcess() noexcept;

/**
 * @brief Result of a plugin trust check.
 */
struct TrustVerdict
{
    bool trusted = true;
    std::string reason; ///< Why the file is not trusted; empty if it is.
};

/**
 * @brief Decide whether a plugin file may be loaded (ARCHITECTURE.md §9.7).
 * @details On POSIX the file and every directory up to the plugin root must be owned by root or the current user and
 * must not be writable by others. Group write is accepted only when the group is the user's own primary group, which
 * is what a 002 umask produces on systems with user-private groups. The file must be a regular file inside the root
 * after symlinks are resolved. On Windows only the containment check applies; the DLL search order is hardened
 * instead.
 * @param file Canonical path of the plugin file.
 * @param root Canonical path of the plugin directory it was found in.
 */
TrustVerdict CheckPluginTrust(const std::filesystem::path& file, const std::filesystem::path& root);

/**
 * @brief Read an environment variable.
 */
std::optional<std::string> GetEnvironment(const char* name);

/**
 * @brief Set an environment variable for this process and its children.
 */
void SetEnvironment(const char* name, const char* value);

} // namespace pash::shell::platform
