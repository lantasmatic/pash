/**
 * @file Shell.h
 * @brief The pash application: global options, plugin loading and dispatch (ARCHITECTURE.md §10).
 */

#pragma once

#include "CommandRegistry.h"
#include "Dispatcher.h"
#include "PluginManager.h"

#include <pash/console/Console.h>

#include <filesystem>
#include <string>
#include <vector>

namespace pash::shell
{

class Shell
{
public:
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

    const CommandRegistry& Registry() const noexcept;

    const PluginManager& Plugins() const noexcept;

    /**
     * @brief Version banner shared by `pash -V` and `pash version`.
     */
    static std::string VersionText();

private:
    struct Options
    {
        int verbosity = 0;
        bool quiet = false;
        bool noPlugins = false;
        std::string color = "auto";
        std::vector<std::string> pluginDirs;
    };

    void LoadPlugins(const std::filesystem::path& executable, const Options& options);

    void ReportPluginProblems() const;

    console::Console _console;
    CommandRegistry _registry;
    PluginManager _plugins;
    Dispatcher _dispatcher;
    bool _shutDown = false;
};

} // namespace pash::shell
