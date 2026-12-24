#include "Shell.h"

#include "BuildConfig.h"
#include "HelpFormatter.h"
#include "Repl.h"
#include "builtins/Builtins.h"
#include "platform/Clipboard.h"
#include "platform/Platform.h"
#include "update/Release.h"

#include <pash/console/Error.h>
#include <pash/console/Prompts.h>
#include <pash/console/Style.h>
#include <pash/console/Terminal.h>
#include <pash/console/Text.h>
#include <pash/sdk/Error.h>
#include <pash/sdk/Version.h>

#include <cloader/version.h>

#include <CLI/CLI.hpp>
#include <nlohmann/json_fwd.hpp>

#include <exception>
#include <memory>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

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

console::ColorPolicy ParseColorPolicy(std::string_view color)
{
    return color == "always"  ? console::ColorPolicy::Always
           : color == "never" ? console::ColorPolicy::Never
                              : console::ColorPolicy::Auto;
}

/**
 * @brief Whether `path` is `root` or inside it, after resolving what exists of both.
 */
bool IsInside(const std::filesystem::path& path, const std::filesystem::path& root)
{
    std::error_code error;
    const std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(path, error);
    const std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(root, error);
    const std::filesystem::path relative = canonicalPath.lexically_relative(canonicalRoot);
    return !relative.empty() && *relative.begin() != "..";
}

} // namespace

Shell::Shell()
    // Console is neither copyable nor movable; `new` initialises it straight from Standard()'s result.
    : _ownedConsole(new console::Console(console::Console::Standard())), _console(*_ownedConsole)
{
}

Shell::Shell(console::Console& console, ShellHooks hooks) : _console(console), _harden(false), _hooks(std::move(hooks))
{
}

Shell::~Shell()
{
    Shutdown();
}

std::string Shell::VersionText()
{
    std::string text = "pash " PASH_VERSION " " PASH_COPYRIGHT "\n";
    text += "SDK API " PASH_DETAIL_STRINGIFY(PASH_SDK_API_MAJOR) "." PASH_DETAIL_STRINGIFY(PASH_SDK_API_MINOR);
    text += ", ABI " PASH_ABI_TAG "\n";

    text += "\n3rd-party libraries:\n";
    text += "  cloader " CLOADER_VERSION "\n";
    text += "  CLI11 " CLI11_VERSION "\n";
    text += "  tinyxml2 " PASH_TINYXML2_VERSION "\n";
    text += "  Monocypher " PASH_MONOCYPHER_VERSION "\n";
    text += "  nlohmann/json " PASH_DETAIL_STRINGIFY(NLOHMANN_JSON_VERSION_MAJOR) "." PASH_DETAIL_STRINGIFY(
        NLOHMANN_JSON_VERSION_MINOR) "." PASH_DETAIL_STRINGIFY(NLOHMANN_JSON_VERSION_PATCH) "\n";
    text += "  PicoSHA2 " PASH_PICOSHA2_VERSION "\n";
    text += "\nCheck out the source code at: https://github.com/" PASH_GITHUB_REPOSITORY;
    return text;
}

void Shell::Warn(const std::string& message) const
{
    _console.Err() << console::Styled{ "pash: warning:", console::styles::Warning } << ' '
                   << console::LinkedText{ message } << '\n';
}

int Shell::Run(int argc, char** argv)
{
    // pash's own clipboard-clearing helper (Clipboard.h): before anything else, and with nothing else on the line.
    if (argc == 2 && std::string_view(argv[1]) == kClearClipboardOption)
    {
        return RunClipboardHelper();
    }
    // The updater launches a fresh process with an empty data home for the post-install check.
    if (argc == 3 && std::string_view(argv[1]) == "--internal-update-probe")
    {
        if (std::string_view(argv[2]) != PASH_VERSION || Initialize(1, argv, true))
        {
            return 1;
        }
        return _registry.Find("git") ? 0 : 1;
    }
    if (const auto stop = Initialize(argc, argv))
    {
        return *stop;
    }
    return Execute();
}

std::optional<int> Shell::Initialize(int argc, char** argv, bool updateProbe)
{
    console::InitializeTerminal();

    try
    {
        _executable = platform::ExecutablePath();
    }
    catch (const std::exception& e)
    {
        _console.Err() << "pash: cannot locate the executable: " << console::LinkedText{ e.what() } << '\n';
        return static_cast<int>(sdk::ExitCode::Error);
    }
    if (_harden)
    {
        platform::HardenProcess();
    }
#ifdef PASH_PLATFORM_WINDOWS
    if (!updateProbe)
    {
        update::CleanupUpdate(_executable.parent_path(), _console.Err());
    }
#endif

    if (const auto stop = ParseOptions(argc, argv, _command))
    {
        return stop;
    }
    if (const auto stop = SetUp(updateProbe))
    {
        return stop;
    }

    if (_options.verbosity >= 2)
    {
        // cloader reads its log level once, on first use, which is the first load below.
        platform::SetEnvironment("CLOADER_LOG", "debug");
    }
    LoadPlugins(_executable);
    return std::nullopt;
}

int Shell::Execute()
{
    if (_command.empty())
    {
        if (_console.IsInteractive())
        {
            return GetRepl().Run();
        }
        _dispatcher->Report({}, "no command given",
                            "run 'pash help' to list commands; the interactive shell needs a terminal");
        return static_cast<int>(sdk::ExitCode::Usage);
    }
    return static_cast<int>(_dispatcher->Dispatch(_command, DispatchMode::OneShot()));
}

Repl& Shell::GetRepl()
{
    if (!_repl)
    {
        if (!_dispatcher)
        {
            throw std::logic_error("the shell is not set up");
        }
        _repl = std::make_unique<Repl>(*this);
    }
    return *_repl;
}

void Shell::RequestExit(int code) noexcept
{
    _exitRequest = code;
}

std::optional<int> Shell::TakeExitRequest() noexcept
{
    return std::exchange(_exitRequest, std::nullopt);
}

void Shell::SetHistory(console::History* history) noexcept
{
    _history = history;
}

console::History* Shell::GetHistory() const noexcept
{
    return _history;
}

std::optional<int> Shell::ParseOptions(int argc, char** argv, std::vector<std::string>& command)
{
    std::ostream& out = _console.Out();
    std::ostream& err = _console.Err();

    std::string user;
    std::string home;
    std::string config;
    int passwordFd = -1;

    CLI::App root("PassBash: a light-weight cross-platform command-line password manager.", "pash");
    root.usage("pash [OPTIONS] COMMAND [ARGS...]");
    root.footer(
        std::string("Run 'pash help' to list commands. Without a command, pash starts the interactive shell.\n\n") +
        kDocumentationHint);
    root.allow_windows_style_options(false);
    root.formatter(std::make_shared<HelpFormatter>());
    // Stop at the first positional: everything from the command name on is handed to that command untouched.
    root.prefix_command();
    root.set_version_flag("-V,--version", VersionText(), "Show the version and exit");
    root.add_option("-u,--user", user, "Profile to use (else PASH_USER, default-profile, or the only profile)")
        ->type_name("PROFILE");
    root.add_option("--home", home, "Data directory (else PASH_HOME, default-home, or the OS default)")
        ->type_name("DIR");
    root.add_option("--config", config, "Configuration file (else PASH_CONFIG or ~/.pash.conf)")->type_name("FILE");
    CLI::Option* passwordStdin = root.add_flag("--password-stdin", _options.passwordStdin,
                                               "Read the master password from the first line of stdin");
    CLI::Option* passwordFdOption =
        root.add_option("--password-fd", passwordFd, "Read the master password from file descriptor N")
            ->type_name("N")
            ->check(CLI::NonNegativeNumber);
    passwordStdin->excludes(passwordFdOption);
    root.add_flag("-y,--yes", _options.yes,
                  "Answer yes to confirmations; needed for destructive commands without a "
                  "terminal");
    root.add_flag("-v,--verbose", _options.verbosity, "More diagnostics; -vv also shows the plugin loader's log");
    root.add_flag("-q,--quiet", _options.quiet, "Do not show warnings about plugins and configuration, or notices");
    // One directory per occurrence, repeatable. Without this a vector option is greedy and would swallow the command.
    root.add_option("--plugin-dir", _options.pluginDirs, "Also load plugins from this directory (for development)")
        ->type_name("DIR")
        ->expected(1)
        ->allow_extra_args(false)
        ->take_all();
    root.add_flag("--no-plugins", _options.noPlugins, "Safe mode: load the built-in commands only");
    root.add_option("--color", _options.color, "When to color output; auto: only on a terminal, unless NO_COLOR is set")
        ->type_name("WHEN")
        ->callback_priority(CLI::CallbackPriority::FirstPreHelp)
        ->check(CLI::IsMember({ "auto", "always", "never" }));

#ifdef PASH_PLATFORM_WINDOWS
    // This ensure_utf8 on Windows will call CommandLineToArgvW to get commandline
    // arguments, which may not be our argv.
    // argv = root.ensure_utf8(argv);
#endif

    try
    {
        root.parse(argc, argv);
    }
    catch (const CLI::ParseError& e)
    {
        if (e.get_exit_code() == 0)
        {
            // CLI11 handles --help and --version before normal color setup.
            _console.SetColorPolicy(ParseColorPolicy(_options.color));
            std::ostringstream text;
            const int status = root.exit(e, text, err);
            out << console::LinkedText{ text.str() };
            return status;
        }
        err << "pash: " << console::LinkedText{ e.what() } << "\nhint: run 'pash --help' for usage\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }

    _options.colorGiven = root.count("--color") > 0;
    if (root.count("--user") > 0)
    {
        _options.user = user;
    }
    if (root.count("--home") > 0)
    {
        _options.home = std::filesystem::path(home);
    }
    if (root.count("--config") > 0)
    {
        if (config.empty())
        {
            err << "pash: --config requires a file path\n";
            return static_cast<int>(sdk::ExitCode::Usage);
        }
        _options.config = std::filesystem::path(config);
    }
    if (root.count("--password-fd") > 0)
    {
        _options.passwordFd = passwordFd;
    }

    // Until the configuration file is read, the command line decides alone.
    _console.SetColorPolicy(ParseColorPolicy(_options.color));

    command = root.remaining();
    if (!command.empty() && command.front().starts_with('-'))
    {
        err << "pash: unknown option '" << command.front() << "'\nhint: run 'pash --help' for usage\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }

    if (_options.passwordStdin && console::IsTty(console::Stream::In))
    {
        err << "pash: --password-stdin: standard input is a terminal, so the password would be shown as it is typed\n"
               "hint: leave it out to be asked with hidden input\n";
        return static_cast<int>(sdk::ExitCode::Usage);
    }
    return std::nullopt;
}

void Shell::EnsureConfiguredHome()
{
    const auto& path = _home.directory;
    std::error_code error;
    const auto status = std::filesystem::status(path, error);
    if (std::filesystem::is_directory(status))
    {
        return;
    }
    const auto utf8 = path.u8string();
    const auto shown = console::EscapeControls(std::string(utf8.begin(), utf8.end()));
    if (status.type() != std::filesystem::file_type::not_found)
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "configured home '" + shown + "': " + (error ? error.message() : "not a directory"));
    }

    Warn("configured home directory '" + shown + "' does not exist");
    if (!_options.yes && !console::Confirm(_console, "Create it now?", false))
    {
        throw sdk::Error(sdk::ExitCode::Error, "configured home was not created");
    }
    CreatePrivateDirectories(path);
}

std::optional<int> Shell::SetUp(bool updateProbe)
{
    std::vector<std::string> warnings;
    try
    {
        // In-process tests must not inherit path overrides from the test runner.
        const auto env = [this](const char* name) { return _hooks ? std::nullopt : platform::GetEnvironment(name); };
        std::optional<std::filesystem::path> configured;
        if (!updateProbe)
        {
            const auto userHome = _hooks ? _hooks->userHome : platform::UserHome(env);
            _configPath = ResolveConfig(_options.config, env, userHome);
            if (!_configPath.empty())
            {
                _config = LoadConfig(_configPath, warnings);
                if (_config.defaultHome)
                {
                    configured = ExpandHome(*_config.defaultHome, _configPath.parent_path(), userHome);
                }
            }
        }
        _home = ResolveHome(_options.home, env, configured);
        // Keep 'config' available to repair a missing or invalid default-home.
        if (_home.source == HomeSource::Config && (_command.empty() || _command.front() != "config"))
        {
            EnsureConfiguredHome();
        }
    }
    catch (const sdk::Error& e)
    {
        _console.Err() << "pash: " << console::LinkedText{ e.what() } << '\n';
        if (!e.Hint().empty())
        {
            _console.Err() << "hint: " << console::LinkedText{ e.Hint() } << '\n';
        }
        return static_cast<int>(e.Code());
    }
    catch (const console::InterruptedError&)
    {
        return static_cast<int>(sdk::ExitCode::Interrupted);
    }
    catch (const console::NoTerminalError&)
    {
        _console.Err() << "pash: cannot confirm home creation without a terminal\nhint: pass --yes to confirm\n";
        return static_cast<int>(sdk::ExitCode::NeedsInteraction);
    }
    catch (const std::exception& e)
    {
        _console.Err() << "pash: " << console::LinkedText{ e.what() } << '\n';
        return static_cast<int>(sdk::ExitCode::Error);
    }

    if (!_options.colorGiven && _config.color)
    {
        _console.SetColorPolicy(ParseColorPolicy(*_config.color));
    }
    if (!_options.quiet)
    {
        for (const std::string& warning : warnings)
        {
            Warn(warning);
        }
    }
    if (_options.verbosity >= 1)
    {
        _console.Err() << "pash: data home: " << _home.directory.string() << " (" << ToString(_home.source) << ")\n";
    }

    _profiles = std::make_unique<ProfileStore>(VaultRoot(_home.directory));
    _services.SetProfiles(_profiles.get());

    const platform::Spawner spawn = Spawner();
    _services.SetSpawner(spawn);

    _unlock = std::make_unique<UnlockChain>(_console, kLockTimeout);
    if (_options.passwordStdin)
    {
        _unlock->Add(std::make_unique<FdPasswordSource>(0));
    }
    else if (_options.passwordFd)
    {
        _unlock->Add(std::make_unique<FdPasswordSource>(*_options.passwordFd));
    }
    if (_config.passwordCommand)
    {
        _unlock->Add(std::make_unique<CommandPasswordSource>(*_config.passwordCommand, _console, spawn));
    }
    _unlock->Add(std::make_unique<TerminalPasswordSource>(_console));

    SessionSettings settings;
    settings.user = _options.user;
    settings.userVariable = platform::GetEnvironment("PASH_USER");
    settings.defaultProfile = _config.defaultProfile;
    _session = std::make_unique<SessionImpl>(*_profiles, *_unlock, std::move(settings));

    ClipboardImpl::Detector detect;
    ClipboardImpl::ClearScheduler schedule;
    if (_hooks)
    {
        detect = _hooks->clipboard;
        schedule = _hooks->scheduleClear;
    }
    else
    {
        detect = [this] {
            // OSC 52 only for a user at a terminal: in a pipe or a script it would write into someone's output.
            console::Terminal* terminal = _console.IsInteractive() ? _console.GetTerminal() : nullptr;
            return platform::DetectClipboard(&platform::GetEnvironment, &platform::FindProgram, terminal);
        };
        schedule = [this](const ClearRequest& request) { ClipboardImpl::SpawnClearHelper(_executable, request); };
    }
    _clipboard = std::make_unique<ClipboardImpl>(std::move(detect), std::move(schedule),
                                                 [this] { return _config.clipboardClear; });
    _services.SetClipboard(_clipboard.get());

    _dispatcher = std::make_unique<Dispatcher>(_registry, _console, *_session, _services, this);
    _dispatcher->SetAssumeYes(_options.yes);
    _services.SetNestedRunner([this](const sdk::NestedShellSpec& spec) { return GetRepl().RunNested(spec); });
    if (_hooks)
    {
        _services.SetInputReader(_hooks->input);
    }
    else
    {
        _services.SetInputReader([](console::SecretSink& out) {
            if (console::IsTty(console::Stream::In))
            {
                throw sdk::Error(sdk::ExitCode::Usage,
                                 "--stdin: standard input is a terminal, so the value would be shown as it is typed",
                                 "leave --stdin out to be asked with hidden input");
            }
            return platform::ReadLineFromFd(0, out);
        });
    }
    return std::nullopt;
}

void Shell::LoadPlugins(const std::filesystem::path& executable)
{
    _plugins.LoadBuiltin(&builtins::NewInstance, _registry);

    if (!_options.noPlugins)
    {
        const std::set<std::string, std::less<>> disabled(_config.disabledPlugins.begin(),
                                                          _config.disabledPlugins.end());

        // A missing bundled directory is fine: pash may have been built with no plugins at all. Tests name theirs, so
        // what they load does not depend on where the test executable is.
        if (!_hooks)
        {
            _plugins.LoadDirectory((executable.parent_path() / PASH_REL_PLUGIN_DIR).lexically_normal(), _registry,
                                   disabled);
        }
        else if (_hooks->bundledPluginDir)
        {
            _plugins.LoadDirectory(*_hooks->bundledPluginDir, _registry, disabled);
        }

        std::vector<std::string> extra = _options.pluginDirs;
        if (const auto variable = platform::GetEnvironment("PASH_PLUGIN_PATH"))
        {
            for (std::string& path : SplitPathList(*variable))
            {
                extra.push_back(std::move(path));
            }
        }
        for (const std::string& directory : extra)
        {
            LoadExtraDirectory(directory, true);
        }

        if (_config.allowUserPlugins)
        {
            LoadExtraDirectory(UserPluginDir(_home.directory), false);
        }
    }

    if (!_options.quiet)
    {
        ReportPluginProblems();
    }
}

void Shell::LoadExtraDirectory(const std::filesystem::path& directory, bool announce)
{
    if (IsInside(directory, VaultRoot(_home.directory)))
    {
        Warn("not loading plugins from '" + directory.string() +
             "': it is inside the vault directory, which may be synced from elsewhere");
        return;
    }
    if (announce && !_options.quiet)
    {
        _console.Err() << "pash: notice: loading plugins from development directory '" << directory.string() << "'\n";
    }
    const std::set<std::string, std::less<>> disabled(_config.disabledPlugins.begin(), _config.disabledPlugins.end());
    if (!_plugins.LoadDirectory(directory, _registry, disabled) && announce)
    {
        Warn("plugin directory '" + directory.string() + "' does not exist");
    }
}

void Shell::ReportPluginProblems() const
{
    for (const PluginRecord& record : _plugins.Records())
    {
        if (record.Failed())
        {
            Warn("plugin '" + record.name + "' " + std::string(ToString(record.status)) + ": " + record.reason);
        }
        for (const std::string& warning : record.warnings)
        {
            Warn("plugin '" + record.name + "': " + warning);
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

    // 1. Wipe the session: the key, the decrypted vault and `$N`, and the history with the interactive shell.
    _services.SetNestedRunner({});
    _services.SetClipboard(nullptr);
    _services.SetProfiles(nullptr);
    _repl.reset();
    if (_session)
    {
        _session->Lock();
        _session->ClearVariables();
    }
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

console::Console& Shell::GetConsole() noexcept
{
    return _console;
}

platform::Spawner Shell::Spawner() const
{
    return _hooks && _hooks->spawn ? _hooks->spawn : platform::Spawner(&platform::Spawn);
}

const GlobalOptions& Shell::Options() const noexcept
{
    return _options;
}

const DataHome& Shell::Home() const noexcept
{
    return _home;
}

const std::filesystem::path& Shell::ConfigPath() const
{
    if (_configPath.empty())
    {
        throw sdk::Error(sdk::ExitCode::Error, "cannot find the user home directory for .pash.conf");
    }
    return _configPath;
}

const Config& Shell::Settings() const noexcept
{
    return _config;
}

std::vector<std::string> Shell::ReloadConfig()
{
    std::vector<std::string> warnings;
    _config = LoadConfig(ConfigPath(), warnings);
    if (!_options.colorGiven)
    {
        _console.SetColorPolicy(ParseColorPolicy(_config.color.value_or("auto")));
    }
    return warnings;
}

const ProfileStore& Shell::Profiles() const
{
    if (!_profiles)
    {
        throw std::logic_error("the shell is not set up");
    }
    return *_profiles;
}

UnlockChain& Shell::Unlock()
{
    if (!_unlock)
    {
        throw std::logic_error("the shell is not set up");
    }
    return *_unlock;
}

SessionImpl& Shell::GetSession()
{
    if (!_session)
    {
        throw std::logic_error("the shell is not set up");
    }
    return *_session;
}

Dispatcher& Shell::GetDispatcher()
{
    if (!_dispatcher)
    {
        throw std::logic_error("the shell is not set up");
    }
    return *_dispatcher;
}

} // namespace pash::shell
