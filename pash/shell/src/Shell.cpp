#include "Shell.h"

#include "BuildConfig.h"
#include "builtins/Builtins.h"
#include "platform/Platform.h"

#include <pash/console/Terminal.h>
#include <pash/sdk/Version.h>

#include <cloader/version.h>

#include <CLI/CLI.hpp>

#include <exception>
#include <ostream>
#include <string_view>

namespace pash::shell
{

namespace
{

std::vector<std::string> SplitPathList(std::string_view list)
{
    std::vector<std::string> paths;
    while (!list.empty())
    {
        const std::size_t separator = list.find(platform::kPathListSeparator);
        const std::string_view item = list.substr(0, separator);
        if (!item.empty())
        {
            paths.emplace_back(item);
        }
        if (separator == std::string_view::npos)
        {
            break;
        }
        list.remove_prefix(separator + 1);
    }
    return paths;
}

} // namespace

Shell::Shell() : _console(console::Console::Standard()), _dispatcher(*this, _registry, _console)
{
}

Shell::~Shell()
{
    Shutdown();
}

std::string Shell::VersionText()
{
    return std::string("pash ") + PASH_VERSION + "\n" + "SDK API " + PASH_DETAIL_STRINGIFY(PASH_SDK_API_MAJOR) "." +
           PASH_DETAIL_STRINGIFY(PASH_SDK_API_MINOR) ", ABI " PASH_ABI_TAG "\n" + "cloader " + CLOADER_VERSION +
           ", CLI11 " + CLI11_VERSION;
}

int Shell::Run(int argc, char** argv)
{
    console::InitializeTerminal();
    std::ostream& out = _console.Out();
    std::ostream& err = _console.Err();

    std::filesystem::path executable;
    try
    {
        executable = platform::ExecutablePath();
    }
    catch (const std::exception& e)
    {
        err << "pash: cannot locate the executable: " << e.what() << '\n';
        return static_cast<int>(sdk::ExitCode::Error);
    }
    platform::HardenProcess();

    Options options;
    CLI::App root("PassBash: a light-weight cross-platform command-line password manager.", "pash");
    root.usage("pash [OPTIONS] COMMAND [ARGS...]");
    root.footer("Run 'pash help' to list commands.");
    root.allow_windows_style_options(false);
    // Stop at the first positional: everything from the command name on is handed to that command untouched.
    root.prefix_command();
    root.set_version_flag("-V,--version", VersionText(), "Show the version and exit");
    root.add_flag("-v,--verbose", options.verbosity, "More diagnostics; -vv also shows the plugin loader's log");
    root.add_flag("-q,--quiet", options.quiet, "Do not warn about plugins that failed to load");
    // One directory per occurrence, repeatable. Without this a vector option is greedy and would swallow the command.
    root.add_option("--plugin-dir", options.pluginDirs, "Also load plugins from this directory (for development)")
        ->type_name("DIR")
        ->expected(1)
        ->allow_extra_args(false)
        ->take_all();
    root.add_flag("--no-plugins", options.noPlugins, "Safe mode: load the built-in commands only");
    root.add_option("--color", options.color, "When to color output; auto: only on a terminal, unless NO_COLOR is set")
        ->type_name("WHEN")
        ->check(CLI::IsMember({ "auto", "always", "never" }));

#ifdef PASH_PLATFORM_WINDOWS
    argv = root.ensure_utf8(argv);
#endif

    try
    {
        root.parse(argc, argv);
    }
    catch (const CLI::ParseError& e)
    {
        if (e.get_exit_code() == 0)
        {
            return root.exit(e, out, err); // --help, --version
        }
        err << "pash: " << e.what() << "\nhint: run 'pash --help' for usage\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }

    _console.SetColorPolicy(options.color == "always"  ? console::ColorPolicy::Always
                            : options.color == "never" ? console::ColorPolicy::Never
                                                       : console::ColorPolicy::Auto);

    const std::vector<std::string> command = root.remaining();
    if (!command.empty() && command.front().starts_with('-'))
    {
        err << "pash: unknown option '" << command.front() << "'\nhint: run 'pash --help' for usage\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }

    if (options.verbosity >= 2)
    {
        // cloader reads its log level once, on first use, which is the first load below.
        platform::SetEnvironment("CLOADER_LOG", "debug");
    }
    LoadPlugins(executable, options);

    if (command.empty())
    {
        err << "pash: no command given\n"
               "hint: run 'pash help' to list commands (the interactive shell is not implemented yet)\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }

    return static_cast<int>(_dispatcher.Dispatch(command));
}

void Shell::LoadPlugins(const std::filesystem::path& executable, const Options& options)
{
    _plugins.LoadBuiltin(&builtins::NewInstance, _registry);

    if (!options.noPlugins)
    {
        // A missing bundled directory is fine: pash may have been built with no plugins at all.
        const std::filesystem::path bundled = (executable.parent_path() / PASH_REL_PLUGIN_DIR).lexically_normal();
        _plugins.LoadDirectory(bundled, _registry);

        std::vector<std::string> extra = options.pluginDirs;
        if (const auto variable = platform::GetEnvironment("PASH_PLUGIN_PATH"))
        {
            for (std::string& path : SplitPathList(*variable))
            {
                extra.push_back(std::move(path));
            }
        }
        for (const std::string& directory : extra)
        {
            if (!options.quiet)
            {
                _console.Err() << "pash: notice: loading plugins from development directory '" << directory << "'\n";
            }
            if (!_plugins.LoadDirectory(directory, _registry))
            {
                _console.Err() << "pash: warning: plugin directory '" << directory << "' does not exist\n";
            }
        }
    }

    if (!options.quiet)
    {
        ReportPluginProblems();
    }
}

void Shell::ReportPluginProblems() const
{
    std::ostream& err = _console.Err();
    for (const PluginRecord& record : _plugins.Records())
    {
        if (record.status != PluginStatus::Loaded)
        {
            err << "pash: warning: plugin '" << record.name << "' " << ToString(record.status) << ": " << record.reason
                << '\n';
        }
        for (const std::string& warning : record.warnings)
        {
            err << "pash: warning: plugin '" << record.name << "': " << warning << '\n';
        }
    }
}

void Shell::Shutdown() noexcept
{
    if (_shutDown)
    {
        return;
    }
    _shutDown = true;

    // 1. Wipe the session: nothing to wipe until the session model lands (roadmap phase 3).
    // 2. Forget every pointer into plugin code.
    _registry.Clear();
    // 3-5. Plugin::Shutdown(), destroy the instances, unload the libraries in reverse order.
    _plugins.Shutdown();
}

const CommandRegistry& Shell::Registry() const noexcept
{
    return _registry;
}

const PluginManager& Shell::Plugins() const noexcept
{
    return _plugins;
}

} // namespace pash::shell
