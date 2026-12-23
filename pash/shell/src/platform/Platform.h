/**
 * @file Platform.h
 * @brief Operating system services used by the shell. Implemented per platform.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pash::console
{
class SecretSink;
} // namespace pash::console

namespace pash::shell::platform
{

/// Separator of directory lists in environment variables such as PASH_PLUGIN_PATH.
#ifdef PASH_PLATFORM_WINDOWS
inline constexpr char kPathListSeparator = ';';
#else
inline constexpr char kPathListSeparator = ':';
#endif

/**
 * @brief Looks up an environment variable. Injected wherever tests need a controlled environment.
 */
using EnvironmentLookup = std::function<std::optional<std::string>(const char* name)>;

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

/// The user profile directory containing .pash.conf.
std::optional<std::filesystem::path> UserHome(const EnvironmentLookup& env);

/**
 * @brief The operating system's default data home for pash (ARCHITECTURE.md §11.1), or nothing if it cannot be
 * determined.
 * @details `$XDG_DATA_HOME/pash` or `~/.local/share/pash` on Linux, `~/Library/Application Support/pash` on macOS, and
 * `%APPDATA%\pash` (FOLDERID_RoamingAppData) on Windows.
 * @param env The environment to consult (XDG_DATA_HOME, HOME; APPDATA as a fallback on Windows).
 */
std::optional<std::filesystem::path> DefaultDataHome(const EnvironmentLookup& env);

/**
 * @brief Create a directory only its owner can use (mode 0700 on POSIX; the inherited ACL on Windows).
 * @return False if it already exists as a directory.
 * @throws core::IoError If it cannot be created, or exists as something else.
 */
bool CreatePrivateDirectory(const std::filesystem::path& directory);

/**
 * @brief Remove a directory and everything in it, read-only files too: git makes its objects read-only, and Windows
 * does not delete such files as they are. Symbolic links are removed, never followed. Nothing if it does not exist.
 * @throws core::IoError If something cannot be removed.
 */
void RemoveTree(const std::filesystem::path& directory);

/**
 * @brief Read one line from a file descriptor, byte by byte and unbuffered, straight into a sink.
 * @details Nothing is read past the line feed, so the rest of the stream stays for whoever reads it next. The line
 * feed and a carriage return before it are not stored. The byte buffer is wiped.
 * @return False if the stream ended before any byte was read.
 * @throws core::IoError If reading fails.
 */
bool ReadLineFromFd(int fd, console::SecretSink& out);

/**
 * @brief The host name, for the prompt's `\h` and `\H`. Empty if unknown.
 */
std::string HostName();

/**
 * @brief Where a child's standard stream goes when it is not captured.
 */
enum class ChildStream : std::uint8_t
{
    Null,    ///< The null device.
    Inherit, ///< pash's own stream.
};

/**
 * @brief A program to run. Never through a shell: argv is passed as it is.
 */
struct SpawnSpec
{
    /// The program and its arguments. A program without a directory is looked up in PATH (on Windows: .exe and .com
    /// files only, never the current directory).
    std::vector<std::string> argv;

    /// Variables added to, or replacing those of, pash's environment.
    std::vector<std::pair<std::string, std::string>> environment;

    /// Variables of pash's environment the child does not get. Names match exactly on POSIX, and ignoring case on
    /// Windows, as the system compares them. `environment` is applied after, so a name in both is set.
    std::vector<std::string> unsetEnvironment;

    /// Written to the child's stdin, which is then closed. Without it, stdin is the null device.
    std::optional<std::string_view> input;

    /// Receives the child's stdout. Without it, stdout goes where `stdoutMode` says. Not together with `input`.
    console::SecretSink* output = nullptr;

    ChildStream stdoutMode = ChildStream::Null;
    ChildStream stderrMode = ChildStream::Inherit;

    /// Captured output beyond this is dropped.
    std::size_t maxOutput = std::size_t{ 1 } << 20;

    /// Wait the way a shell waits for a job in the foreground: Ctrl-C and Ctrl-\ reach the child, which may stop,
    /// while pash only notes them (SpawnResult::interrupted) and carries on. The child gets the default handling of
    /// both, unless pash ignores them already (pash run with `nohup`, say), which it then inherits, as with system().
    /// Not together with `detached`.
    bool foreground = false;

    /// Start the child in a session of its own (POSIX_SPAWN_SETSID where available; DETACHED_PROCESS and a new process
    /// group on Windows), so Ctrl-C and a closed terminal never reach it. On Windows Spawn() then returns once the
    /// input is written, without waiting, and the exit code is 0. POSIX has no way to give a child away, so Spawn()
    /// still waits there: a detached child that runs for long must fork into the background itself, as the clipboard
    /// helper does (Daemonize()).
    bool detached = false;
};

#ifdef PASH_PLATFORM_WINDOWS
/// Start the updater separately so it can wait for this process to release its executable and DLLs.
void DetachUpdater(SpawnSpec& spec);
#endif

/**
 * @brief How a child ended.
 */
struct SpawnResult
{
    int exitCode = -1;            ///< The exit status; 128 + the signal number if a signal ended it (POSIX).
    bool outputTruncated = false; ///< Whether output beyond SpawnSpec::maxOutput was dropped.
    bool interrupted = false;     ///< SpawnSpec::foreground: whether Ctrl-C or Ctrl-\ came while waiting.
};

/**
 * @brief Runs a program: Spawn(), or a stand-in in tests.
 */
using Spawner = std::function<SpawnResult(const SpawnSpec&)>;

/**
 * @brief Look a program up in PATH, the way Spawn() does.
 * @return Its path, or nothing if there is none. A name with a directory is returned as it is if it exists.
 */
std::optional<std::filesystem::path> FindProgram(std::string_view name);

/**
 * @brief Carry on in the background: the caller's parent sees this process exit at once.
 * @details POSIX: fork, the parent exits, and the child starts a new session in `/` with its standard streams on the
 * null device. Windows: nothing to do, since Spawn() with SpawnSpec::detached does not wait.
 * @return False if it failed; the process then carries on in the foreground.
 */
bool Daemonize() noexcept;

/**
 * @brief Run a program and wait for it.
 * @details The program is looked up with FindProgram(), so an empty or relative entry in PATH is never searched.
 * @throws core::IoError If it cannot be started, for example because it does not exist.
 * @throws std::invalid_argument If argv is empty, both input and output are given, or both foreground and detached.
 */
SpawnResult Spawn(const SpawnSpec& spec);

} // namespace pash::shell::platform
