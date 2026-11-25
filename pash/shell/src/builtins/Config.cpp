// config: show or change the settings in pash.conf (ARCHITECTURE.md §11.1).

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
 * @brief The settings the commands declare (ArgSpec::Setting()), by key. pash never checks them.
 */
std::map<std::string, const sdk::SettingDef*, std::less<>> Declared(const Shell& shell)
{
    std::map<std::string, const sdk::SettingDef*, std::less<>> settings;
    for (const RegisteredCommand* command : shell.Registry().Commands())
    {
        for (const sdk::SettingDef& setting : command->spec.Settings())
        {
            settings.emplace(setting.key, &setting);
        }
    }
    return settings;
}

void List(std::ostream& out, const Config& config, const std::vector<std::string>& configured, const Shell& shell)
{
    console::Table table({ {}, {}, {} });
    const auto row = [&](const std::string& key, const std::string& value, bool set) {
        table.AddRow({ console::Cell(key, console::styles::Strong),
                       value.empty() ? console::Cell("(none)", console::styles::Muted)
                                     : console::Cell(console::EscapeControls(value)),
                       set ? console::Cell() : console::Cell("default", console::styles::Muted) });
    };
    const auto isSet = [&](std::string_view key) {
        return std::find(configured.begin(), configured.end(), key) != configured.end();
    };
    for (const ConfigKey& key : ConfigKeys())
    {
        row(std::string(key.name), ConfigValue(config, key.name), isSet(key.name));
    }
    // Then the plugin settings: those the commands declare, and whatever else pash.conf sets.
    std::map<std::string, std::string, std::less<>> plugins;
    for (const auto& [key, setting] : Declared(shell))
    {
        plugins.emplace(key, setting->defaultValue);
    }
    for (const auto& [key, value] : config.pluginSettings)
    {
        plugins.insert_or_assign(key, value);
    }
    for (const auto& [key, value] : plugins)
    {
        row(console::EscapeControls(key), value, isSet(key));
    }
    table.Print(out);
}

/**
 * @brief `config --keys`: every key with its default and what it does, one under the other, so long descriptions fit
 * a narrow terminal. The plugin settings come last.
 */
void ListKeys(std::ostream& out, const Shell& shell)
{
    const auto describe = [&](std::string_view name, std::string_view defaultValue, std::string_view help) {
        out << console::Styled{ std::string(name), console::styles::Strong };
        if (!defaultValue.empty())
        {
            out << console::Styled{ " = " + std::string(defaultValue), console::styles::Muted };
        }
        out << "\n    " << help << '\n';
    };
    for (const ConfigKey& key : ConfigKeys())
    {
        describe(key.name, key.defaultValue, key.help);
    }
    for (const auto& [key, setting] : Declared(shell))
    {
        describe(key, setting->defaultValue, setting->help);
    }
}

/**
 * @brief Refuse a key that is neither pash's nor a plugin's.
 * @param writing A new value needs a well-formed plugin key; reading or removing takes any line pash.conf has.
 */
void CheckKey(std::string_view key, bool writing)
{
    if (FindConfigKey(key))
    {
        return;
    }
    if (IsPluginKey(key) && (!writing || sdk::IsSettingKey(key)))
    {
        return;
    }
    throw sdk::Error(ExitCode::Usage, "'" + console::EscapeControls(key) + "' is not a valid KEY",
                     IsPluginKey(key) ? "a plugin setting is written <plugin>.<name>, in lower case"
                                      : "run 'config --keys' to see every key");
}

/**
 * @brief Replace pash.conf, creating the data home if need be.
 */
void Write(const std::filesystem::path& home, const std::filesystem::path& file, const std::string& text)
{
    CreatePrivateDirectories(home);
    // A pash.conf that is a symlink (kept with the dotfiles, say) stays one: the file it points to is replaced.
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
    : BuiltinCommand("config", category::Shell, "Show or change the settings in pash.conf", {})
{
}

void ConfigCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("key",
                    "Setting to show or change (see --keys), or a plugin's (<plugin>.<name>); without one, every "
                    "setting is listed")
        .Kind(sdk::ValueKind::Setting);
    spec.Positional("value", "Its new value").Placeholder("VALUE");
    spec.Flag("unset", "--unset", "Remove the setting from pash.conf, so that its default applies").Excludes("value");
    spec.Flag("keys", "-k,--keys", "List the keys of pash.conf, their defaults and what they do")
        .Excludes("key")
        .Excludes("unset");
    spec.Flag("path", "--path", "Show where pash.conf is").Excludes("key").Excludes("unset").Excludes("keys");
}

ExitCode ConfigCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    Shell& shell = ContextImpl::From(ctx).GetShell();
    const std::filesystem::path& home = shell.Home().directory;
    const std::filesystem::path file = ConfigFile(home);
    std::ostream& out = ctx.GetConsole().Out();
    if (args.Flag("path"))
    {
        out << PathText(file) << '\n';
        return ExitCode::Ok;
    }
    if (args.Flag("keys"))
    {
        ListKeys(out, shell);
        return ExitCode::Ok;
    }

    const auto key = args.Get("key");
    const auto value = args.Get("value");
    if (args.Flag("unset") && !key)
    {
        throw sdk::Error(ExitCode::Usage, "--unset needs a KEY");
    }
    if (key)
    {
        CheckKey(*key, value.has_value());
    }

    const std::string text = ReadConfigText(file).value_or("");
    std::vector<std::string> ignored; // shown when pash started
    const Config config = ParseConfig(text, "pash.conf", ignored);
    if (!key)
    {
        List(out, config, KeysInConfig(text), shell);
        return ExitCode::Ok;
    }
    if (!value && !args.Flag("unset"))
    {
        if (IsPluginKey(*key) && !config.pluginSettings.contains(*key))
        {
            const auto declared = Declared(shell);
            const auto found = declared.find(*key);
            if (found == declared.end())
            {
                throw sdk::Error(ExitCode::Error, "'" + console::EscapeControls(*key) + "' is not set",
                                 "a plugin describes its settings in its help");
            }
            out << found->second->defaultValue << '\n';
            return ExitCode::Ok;
        }
        out << ConfigValue(config, *key) << '\n';
        return ExitCode::Ok;
    }

    if (value)
    {
        if (const std::string problem = CheckConfigValue(*key, *value); !problem.empty())
        {
            throw sdk::Error(ExitCode::Usage, problem, "run 'config' to see every setting");
        }
    }
    const std::string edited = EditConfigText(text, *key, value);
    if (edited == text)
    {
        return ExitCode::Ok; // already so
    }
    Write(home, file, edited);

    (void)shell.ReloadConfig(); // the rest of the file was checked, and warned about, when pash started
    const ConfigKey* described = FindConfigKey(*key);
    if (ctx.GetSession().IsInteractive() && described && !described->live)
    {
        Notice(ctx, "'" + std::string(*key) + "' takes effect when pash starts again");
    }
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
