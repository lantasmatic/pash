/**
 * @file Shell.h
 * @brief The pash application: global options, data home, plugins, session and dispatch (ARCHITECTURE.md §10).
 */

#pragma once

#include "Clipboard.h"
#include "CommandRegistry.h"
#include "Config.h"
#include "Dispatcher.h"
#include "Options.h"
#include "Paths.h"
#include "PluginManager.h"
#include "ProfileStore.h"
#include "ServicesImpl.h"
#include "SessionImpl.h"
#include "UnlockChain.h"

#include <pash/console/ConsoleIO.h>
#include <pash/console/History.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pash::shell
{

class Repl;

/**
 * @brief What tests replace: the bundled plugins next to the executable, and the system clipboard.
 */
struct ShellHooks
{
    /// Isolate configuration from the account running the tests.
    std::optional<std::filesystem::path> userHome;

    /// The directory of the bundled plugins; none means no bundled plugins.
    std::optional<std::filesystem::path> bundledPluginDir;

    /// Chooses the clipboard; empty means there is none.
    ClipboardImpl::Detector clipboard;

    /// Arranges the auto-clear; empty means the clipboard is never cleared automatically.
    ClipboardImpl::ClearScheduler scheduleClear;

    /// Standard input for commands (`--stdin`); empty means there is none.
    ServicesImpl::InputReader input;

    /// Runs programs, for commands (Services::RunProcess()) and `password-command`; empty means platform::Spawn().
    platform::Spawner spawn;
};

class Shell
{
public:
    /// How long a command waits for another pash process to release a vault (ARCHITECTURE.md §5.3).
    static constexpr std::chrono::milliseconds kLockTimeout{ 3000 };

    /**
     * @brief The real pash: the process's standard streams and controlling terminal, and process hardening.
     */
    Shell();

    /**
     * @brief A shell over a console the caller owns, without process hardening. For tests: the bundled plugins and the
     * clipboard come from the hooks only.
     */
    explicit Shell(console::Console& console, ShellHooks hooks = {});

    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;
    ~Shell();

    /**
     * @brief Run pash with the process's command line: Initialize(), then Execute().
     * @return The process exit code.
     */
    int Run(int argc, char** argv);

    /**
     * @brief Parse the global options, read the configuration file, resolve the data home, build the session and load
     * the plugins.
     * @return An exit code if pash should stop already (help, version, a usage error).
     */
    std::optional<int> Initialize(int argc, char** argv, bool updateProbe = false);

    /**
     * @brief Run the command the command line named, or the interactive shell.
     */
    int Execute();

    /**
     * @brief Release everything in the order of ARCHITECTURE.md §9.5. Called explicitly by main(), and safe to call
     * twice.
     */
    void Shutdown() noexcept;

    /**
     * @brief Version banner shared by `pash -V` and `pash version`.
     */
    static std::string VersionText();

    static constexpr char kDocumentationHint[] = "Read the documentation at https://lantasmatic.github.io/pash/";

    // ---------- for the built-ins; valid once Run() has set them up

    const CommandRegistry& Registry() const noexcept;

    const PluginManager& Plugins() const noexcept;

    console::Console& GetConsole() noexcept;

    /// Process launcher shared by the built-ins and command services.
    platform::Spawner Spawner() const;

    const GlobalOptions& Options() const noexcept;

    const DataHome& Home() const noexcept;

    const std::filesystem::path& ConfigPath() const;

    const Config& Settings() const noexcept;

    /**
     * @brief Read the configuration file again, after `config` changed it, and apply what a running shell can: the
     * color (unless
     * --color was given), auto-lock and clipboard-clear. The other keys take effect at the next start.
     * @return The warnings about the configuration file.
     */
    std::vector<std::string> ReloadConfig();

    const ProfileStore& Profiles() const;

    UnlockChain& Unlock();

    SessionImpl& GetSession();

    Dispatcher& GetDispatcher();

    // ---------- the interactive shell's hooks for `exit` and `history`

    /**
     * @brief `exit [CODE]`: leave the innermost interactive shell after this command.
     */
    void RequestExit(int code) noexcept;

    /**
     * @brief The exit request, if any, which is cleared.
     */
    std::optional<int> TakeExitRequest() noexcept;

    /**
     * @brief The history of the running interactive shell, or null. Not owned.
     */
    void SetHistory(console::History* history) noexcept;

    console::History* GetHistory() const noexcept;

    /**
     * @brief The interactive shell, created on first use: for `pash` on a terminal, and for nested shells, which a
     * one-shot `edit` opens too.
     */
    Repl& GetRepl();

private:
    /**
     * @brief Parse the global options into _options.
     * @return An exit code if pash should stop (help, version, a usage error).
     */
    std::optional<int> ParseOptions(int argc, char** argv, std::vector<std::string>& command);

    /**
     * @brief Read the configuration file, resolve the data home, and build the session and the dispatcher.
     * @return An exit code if pash cannot go on.
     */
    std::optional<int> SetUp(bool updateProbe);

    void EnsureConfiguredHome();

    void LoadPlugins(const std::filesystem::path& executable);

    /**
     * @brief Load one extra plugin directory (`--plugin-dir`, PASH_PLUGIN_PATH, user plugins), unless it is inside
     * the vault directory, which is git-synced (ARCHITECTURE.md §9.7).
     */
    void LoadExtraDirectory(const std::filesystem::path& directory, bool announce);

    void ReportPluginProblems() const;

    void Warn(const std::string& message) const;

    std::unique_ptr<console::Console> _ownedConsole; // the standard console, when the shell owns it
    console::Console& _console;
    bool _harden = true;
    std::optional<ShellHooks> _hooks;  // set for tests
    std::vector<std::string> _command; // the command line after the global options
    std::filesystem::path _executable;
    std::optional<int> _exitRequest;
    console::History* _history = nullptr;
    CommandRegistry _registry;
    PluginManager _plugins;
    ServicesImpl _services;
    std::unique_ptr<ClipboardImpl> _clipboard;
    GlobalOptions _options;
    std::filesystem::path _configPath;
    DataHome _home;
    Config _config;
    std::unique_ptr<ProfileStore> _profiles;
    std::unique_ptr<UnlockChain> _unlock;
    std::unique_ptr<SessionImpl> _session;   // after _profiles and _unlock, which it uses
    std::unique_ptr<Dispatcher> _dispatcher; // after _session, which it uses
    std::unique_ptr<Repl> _repl;             // after _dispatcher, which it uses
    bool _shutDown = false;
};

} // namespace pash::shell
