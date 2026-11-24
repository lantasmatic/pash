/**
 * @file Shell.h
 * @brief The pash application: global options, data home, plugins, session and dispatch (ARCHITECTURE.md §10).
 */

#pragma once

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

#include <pash/console/Console.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pash::shell
{

class Shell
{
public:
    /// How long a command waits for another pash process to release a vault (ARCHITECTURE.md §5.3).
    static constexpr std::chrono::milliseconds kLockTimeout{ 3000 };

    Shell();
    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;
    ~Shell();

    /**
     * @brief Run pash with the process's command line.
     * @return The process exit code.
     */
    int Run(int argc, char** argv);

    /**
     * @brief Release everything in the order of ARCHITECTURE.md §9.5. Called explicitly by main(), and safe to call
     * twice.
     */
    void Shutdown() noexcept;

    /**
     * @brief Version banner shared by `pash -V` and `pash version`.
     */
    static std::string VersionText();

    // ---------- for the built-ins; valid once Run() has set them up

    const CommandRegistry& Registry() const noexcept;

    const PluginManager& Plugins() const noexcept;

    console::Console& GetConsole() noexcept;

    const GlobalOptions& Options() const noexcept;

    const DataHome& Home() const noexcept;

    const Config& Settings() const noexcept;

    const ProfileStore& Profiles() const;

    UnlockChain& Unlock();

    SessionImpl& GetSession();

    Dispatcher& GetDispatcher();

private:
    /**
     * @brief Parse the global options into _options.
     * @return An exit code if pash should stop (help, version, a usage error).
     */
    std::optional<int> ParseOptions(int argc, char** argv, std::vector<std::string>& command);

    /**
     * @brief Resolve the data home, read pash.conf, and build the session and the dispatcher.
     * @return An exit code if pash cannot go on.
     */
    std::optional<int> SetUp(const std::filesystem::path& executable);

    void LoadPlugins(const std::filesystem::path& executable);

    /**
     * @brief Load one extra plugin directory (`--plugin-dir`, PASH_PLUGIN_PATH, user plugins), unless it is inside
     * the vault directory, which is git-synced (ARCHITECTURE.md §9.7).
     */
    void LoadExtraDirectory(const std::filesystem::path& directory, bool announce);

    void ReportPluginProblems() const;

    void Warn(const std::string& message) const;

    console::Console _console;
    CommandRegistry _registry;
    PluginManager _plugins;
    ServicesImpl _services;
    GlobalOptions _options;
    DataHome _home;
    Config _config;
    std::unique_ptr<ProfileStore> _profiles;
    std::unique_ptr<UnlockChain> _unlock;
    std::unique_ptr<SessionImpl> _session;   // after _profiles and _unlock, which it uses
    std::unique_ptr<Dispatcher> _dispatcher; // after _session, which it uses
    bool _shutDown = false;
};

} // namespace pash::shell
