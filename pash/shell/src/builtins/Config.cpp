// config: show or change the settings in pash.conf (ARCHITECTURE.md §11.1).

#include "Config.h"
#include "ContextImpl.h"
#include "Paths.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/console/Style.h>
#include <pash/console/Table.h>
#include <pash/core/Files.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <filesystem>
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

void List(std::ostream& out, const Config& config, const std::vector<std::string>& configured)
{
    console::Table table({ {}, {}, {} });
    for (const ConfigKey& key : ConfigKeys())
    {
        const bool set = std::find(configured.begin(), configured.end(), key.name) != configured.end();
        const std::string value = ConfigValue(config, key.name);
        table.AddRow({ console::Cell(std::string(key.name), console::styles::Strong),
                       value.empty() ? console::Cell("(none)", console::styles::Muted) : console::Cell(value),
                       set ? console::Cell() : console::Cell("default", console::styles::Muted) });
    }
    table.Print(out);
}

/**
 * @brief `config --keys`: every key with its default and what it does, one under the other, so long descriptions fit
 * a narrow terminal.
 */
void ListKeys(std::ostream& out)
{
    for (const ConfigKey& key : ConfigKeys())
    {
        out << console::Styled{ std::string(key.name), console::styles::Strong };
        if (!key.defaultValue.empty())
        {
            out << console::Styled{ " = " + std::string(key.defaultValue), console::styles::Muted };
        }
        out << "\n    " << key.help << '\n';
    }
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
    std::vector<std::string> keys;
    for (const ConfigKey& key : ConfigKeys())
    {
        keys.emplace_back(key.name);
    }
    spec.Positional("key", "Setting to show or change (see --keys); without one, every setting is listed")
        .Choice(std::move(keys))
        .HideChoices()
        .Placeholder("KEY");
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
        ListKeys(out);
        return ExitCode::Ok;
    }

    const auto key = args.Get("key");
    const auto value = args.Get("value");
    if (args.Flag("unset") && !key)
    {
        throw sdk::Error(ExitCode::Usage, "--unset needs a KEY");
    }

    const std::string text = ReadConfigText(file).value_or("");
    std::vector<std::string> ignored; // shown when pash started
    const Config config = ParseConfig(text, "pash.conf", ignored);
    if (!key)
    {
        List(out, config, KeysInConfig(text));
        return ExitCode::Ok;
    }
    if (!value && !args.Flag("unset"))
    {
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
