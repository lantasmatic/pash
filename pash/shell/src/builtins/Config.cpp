// config: show or change the settings in .pash.conf (ARCHITECTURE.md §11.1).

#include "Config.h"
#include "ContextImpl.h"
#include "Paths.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/console/Style.h>
#include <pash/console/Table.h>
#include <pash/console/Text.h>
#include <pash/core/Files.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <ostream>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

std::string PathText(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return { text.begin(), text.end() };
}

/**
 * @brief Every key `config` knows: pash's own, then the settings the commands declare (ArgSpec::Setting()), by key.
 */
std::vector<ConfigKey> KnownKeys(const Shell& shell)
{
    std::map<std::string_view, const sdk::SettingDef*> declared;
    for (const RegisteredCommand* command : shell.Registry().Commands())
    {
        for (const sdk::SettingDef& setting : command->spec.Settings())
        {
            declared.emplace(setting.key, &setting);
        }
    }
    std::vector<ConfigKey> keys(ConfigKeys().begin(), ConfigKeys().end());
    for (const auto& [name, setting] : declared)
    {
        keys.push_back({ .setting = *setting, .live = true, .store = {} });
    }
    return keys;
}

const ConfigKey* Find(const std::vector<ConfigKey>& keys, std::string_view name)
{
    const auto found =
        std::find_if(keys.begin(), keys.end(), [name](const ConfigKey& key) { return key.setting.key == name; });
    return found == keys.end() ? nullptr : &*found;
}

/**
 * @brief The key named on the command line.
 * @details A key with a dot that no command declares is still a plugin's: pash keeps plugin settings as written, so it
 * has no default and takes any value. A new value needs a well-formed key; reading or removing takes any line
 * .pash.conf has.
 */
ConfigKey Resolve(const std::vector<ConfigKey>& keys, std::string_view name, bool writing)
{
    if (const ConfigKey* known = Find(keys, name))
    {
        return *known;
    }
    if (IsPluginKey(name) && (!writing || sdk::IsSettingKey(name)))
    {
        return { .setting = { .key = std::string(name), .help = {}, .defaultValue = {}, .check = {} },
                 .live = true,
                 .store = {} };
    }
    throw sdk::Error(ExitCode::Usage, "'" + console::EscapeControls(name) + "' is not a valid KEY",
                     IsPluginKey(name) ? "a plugin setting is written <plugin>.<name>, in lower case"
                                       : "run 'config --keys' to see every key");
}

/**
 * @brief Every key with its value, and "default" where .pash.conf does not set it. Then the plugin settings that
 * .pash.conf sets but no command declares.
 */
void List(std::ostream& out, const Config& config, const std::vector<ConfigKey>& keys)
{
    console::Table table({ {}, {}, {} });
    const auto row = [&](std::string_view name, const std::string& value) {
        const bool set = config.values.contains(name);
        table.AddRow({ console::Cell(console::EscapeControls(name), console::styles::Strong),
                       value.empty() ? console::Cell("(none)", console::styles::Muted)
                                     : console::Cell(console::EscapeControls(value)),
                       set ? console::Cell() : console::Cell("default", console::styles::Muted) });
    };
    for (const ConfigKey& key : keys)
    {
        row(key.setting.key, ConfigValue(config, key));
    }
    for (const auto& [name, value] : config.values)
    {
        if (!Find(keys, name))
        {
            row(name, value);
        }
    }
    table.Print(out);
}

/**
 * @brief `config --keys`: every key with its default and what it does, one under the other, so long descriptions fit
 * a narrow terminal.
 */
void ListKeys(std::ostream& out, const std::vector<ConfigKey>& keys)
{
    for (const ConfigKey& key : keys)
    {
        out << console::Styled{ key.setting.key, console::styles::Strong };
        if (!key.setting.defaultValue.empty())
        {
            out << console::Styled{ " = " + key.setting.defaultValue, console::styles::Muted };
        }
        out << "\n    " << key.setting.help << '\n';
    }
}

/**
 * @brief Replace .pash.conf without touching the data home.
 */
void Write(const std::filesystem::path& file, const std::string& text)
{
    // A .pash.conf that is a symlink (kept with the dotfiles, say) stays one: the file it points to is replaced.
    std::filesystem::path target = file;
    std::error_code error;
    if (std::filesystem::is_symlink(file, error))
    {
        target = std::filesystem::weakly_canonical(file, error);
        if (error)
        {
            throw core::IoError("cannot follow the symlink '" + PathText(file) + "'", error);
        }
    }
    core::WriteFileAtomically(target, std::as_bytes(std::span<const char>(text.data(), text.size())));
}

} // namespace

ConfigCommand::ConfigCommand()
    : BuiltinCommand("config", category::Shell, "Show or change the settings in .pash.conf", {})
{
}

void ConfigCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("key",
                    "Setting to show or change (see --keys), or a plugin's (<plugin>.<name>); without one, every "
                    "setting is listed")
        .Kind(sdk::ValueKind::Setting);
    spec.Positional("value", "Its new value").Placeholder("VALUE");
    spec.Flag("unset", "--unset", "Remove the setting from .pash.conf, so that its default applies").Excludes("value");
    spec.Flag("keys", "-k,--keys", "List the keys of .pash.conf, their defaults and what they do")
        .Excludes("key")
        .Excludes("unset");
    spec.Flag("path", "--path", "Show where .pash.conf is").Excludes("key").Excludes("unset").Excludes("keys");
    spec.Flag("home", "--home", "Show the current data home directory")
        .Excludes("key")
        .Excludes("unset")
        .Excludes("keys")
        .Excludes("path");
}

ExitCode ConfigCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    Shell& shell = ContextImpl::From(ctx).GetShell();
    std::ostream& out = ctx.GetConsole().Out();
    if (args.Flag("home"))
    {
        out << PathText(shell.Home().directory) << '\n';
        return ExitCode::Ok;
    }
    const auto& file = shell.ConfigPath();
    if (args.Flag("path"))
    {
        out << PathText(file) << '\n';
        return ExitCode::Ok;
    }
    const std::vector<ConfigKey> keys = KnownKeys(shell);
    if (args.Flag("keys"))
    {
        ListKeys(out, keys);
        return ExitCode::Ok;
    }

    const auto name = args.Get("key");
    const auto value = args.Get("value");
    if (args.Flag("unset") && !name)
    {
        throw sdk::Error(ExitCode::Usage, "--unset needs a KEY");
    }

    const std::string text = ReadConfigText(file).value_or("");
    std::vector<std::string> ignored; // shown when pash started
    const Config config = ParseConfig(text, ".pash.conf", ignored);
    if (!name)
    {
        List(out, config, keys);
        return ExitCode::Ok;
    }
    const ConfigKey key = Resolve(keys, *name, value.has_value());
    if (!value && !args.Flag("unset"))
    {
        if (!config.values.contains(*name) && !Find(keys, *name))
        {
            throw sdk::Error(ExitCode::Error, "'" + console::EscapeControls(*name) + "' is not set",
                             "a plugin describes its settings in its help");
        }
        out << ConfigValue(config, key) << '\n';
        return ExitCode::Ok;
    }

    if (value)
    {
        if (const std::string problem = CheckConfigValue(key, *value); !problem.empty())
        {
            throw sdk::Error(ExitCode::Usage, problem, "run 'config --keys' to see what each setting takes");
        }
    }
    const std::string edited = EditConfigText(text, *name, value);
    if (edited == text)
    {
        return ExitCode::Ok; // already so
    }
    Write(file, edited);

    (void)shell.ReloadConfig(); // the rest of the file was checked, and warned about, when pash started
    if (ctx.GetSession().IsInteractive() && !key.live)
    {
        Notice(ctx, "'" + key.setting.key + "' takes effect when pash starts again");
    }
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
