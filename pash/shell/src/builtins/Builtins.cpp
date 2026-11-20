#include "builtins/Builtins.h"

#include "ContextImpl.h"
#include "Dispatcher.h"
#include "Shell.h"

#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

constexpr std::string_view kBuiltinCategory = "Built-in";

std::string DescribeAccess(sdk::Access access)
{
    switch (access)
    {
    case sdk::Access::None:
        return {};
    case sdk::Access::Profile:
        return "needs a profile";
    case sdk::Access::Read:
        return "needs unlock";
    case sdk::Access::Write:
        return "needs unlock, writes";
    }
    return {};
}

std::string NamesOf(const RegisteredCommand& entry)
{
    std::string names = entry.name;
    for (const std::string& alias : entry.aliases)
    {
        names += ", " + alias;
    }
    return names;
}

// ---------- help

struct HelpArgs
{
    std::string command;
};

ExitCode ShowCommandHelp(sdk::Context& ctx, const Shell& shell, const std::string& name)
{
    const RegisteredCommand* entry = shell.Registry().Find(name);
    if (!entry)
    {
        const auto suggestion = shell.Registry().Suggest(name);
        throw sdk::Error(ExitCode::Usage, "unknown command '" + name + "'",
                         suggestion ? "did you mean '" + *suggestion + "'?" : "run 'pash help' to list commands");
    }

    const sdk::CommandInfo& info = entry->command->Info();
    std::unique_ptr<sdk::Invocation> invocation;
    std::string text;
    try
    {
        invocation = entry->command->NewInvocation();
        CLI::App app;
        Dispatcher::ConfigureApp(app, info);
        invocation->Define(app);
        text = app.help();
    }
    catch (const std::exception& e)
    {
        throw sdk::Error(ExitCode::Error, "internal error in plugin '" + entry->plugin + "': " + e.what());
    }

    std::ostream& out = ctx.GetConsole().Out();
    out << text;
    if (!text.empty() && text.back() != '\n')
    {
        out << '\n';
    }
    out << '\n';
    if (!entry->aliases.empty())
    {
        out << "Aliases: " << NamesOf(*entry).substr(entry->name.size() + 2) << '\n';
    }
    if (const std::string access = DescribeAccess(info.access); !access.empty())
    {
        out << "Access:  " << access << '\n';
    }
    out << "Plugin:  " << entry->plugin << '\n';
    return ExitCode::Ok;
}

ExitCode ShowOverview(sdk::Context& ctx, const Shell& shell)
{
    // Group by category; the built-ins come first, the rest alphabetically.
    std::map<std::string, std::vector<const RegisteredCommand*>> categories;
    std::size_t width = 0;
    for (const RegisteredCommand* entry : shell.Registry().Commands())
    {
        if (entry->hidden)
        {
            continue;
        }
        const sdk::CommandInfo& info = entry->command->Info();
        std::string category = entry->builtin ? std::string(kBuiltinCategory)
                                              : (info.category.empty() ? std::string("Other") : info.category);
        categories[category].push_back(entry);
        width = std::max(width, NamesOf(*entry).size());
    }

    std::ostream& out = ctx.GetConsole().Out();
    out << "Usage: pash [OPTIONS] COMMAND [ARGS...]\n";

    auto printCategory = [&](const std::string& category, const std::vector<const RegisteredCommand*>& entries) {
        out << '\n' << category << ":\n";
        for (const RegisteredCommand* entry : entries)
        {
            const sdk::CommandInfo& info = entry->command->Info();
            out << "  " << std::left << std::setw(static_cast<int>(width)) << NamesOf(*entry) << "  " << info.summary;
            if (const std::string access = DescribeAccess(info.access); !access.empty())
            {
                out << " [" << access << "]";
            }
            out << '\n';
        }
    };

    if (auto it = categories.find(std::string(kBuiltinCategory)); it != categories.end())
    {
        printCategory(it->first, it->second);
    }
    for (const auto& [category, entries] : categories)
    {
        if (category != kBuiltinCategory)
        {
            printCategory(category, entries);
        }
    }

    out << "\nRun 'pash help COMMAND' for the usage of a command, and 'pash --help' for global options.\n";

    const auto& records = shell.Plugins().Records();
    const auto failed = std::count_if(records.begin(), records.end(),
                                      [](const PluginRecord& record) { return record.status != PluginStatus::Loaded; });
    if (failed > 0)
    {
        out << failed << " plugin(s) could not be loaded; run 'pash plugins' for details.\n";
    }
    return ExitCode::Ok;
}

ExitCode RunHelp(sdk::Context& ctx, const HelpArgs& args)
{
    const Shell& shell = ContextImpl::From(ctx).GetShell();
    return args.command.empty() ? ShowOverview(ctx, shell) : ShowCommandHelp(ctx, shell, args.command);
}

// ---------- version

struct NoArgs
{
};

ExitCode RunVersion(sdk::Context& ctx, const NoArgs&)
{
    ctx.GetConsole().Out() << Shell::VersionText() << '\n';
    return ExitCode::Ok;
}

// ---------- plugins

ExitCode RunPlugins(sdk::Context& ctx, const NoArgs&)
{
    const Shell& shell = ContextImpl::From(ctx).GetShell();
    std::ostream& out = ctx.GetConsole().Out();

    std::size_t width = 0;
    for (const PluginRecord& record : shell.Plugins().Records())
    {
        width = std::max(width, record.name.size());
    }

    // One line per candidate, so the output is easy to grep.
    for (const PluginRecord& record : shell.Plugins().Records())
    {
        out << std::left << std::setw(10) << ToString(record.status) << std::setw(static_cast<int>(width))
            << record.name << "  " << std::setw(8) << (record.version.empty() ? "-" : record.version) << "  "
            << (record.builtin ? std::string("(built in)") : record.path.string());
        if (!record.reason.empty())
        {
            out << ": " << record.reason;
        }
        out << '\n';
        for (const std::string& warning : record.warnings)
        {
            out << std::string(10, ' ') << "warning: " << warning << '\n';
        }
    }
    return ExitCode::Ok;
}

// ---------- the plugin

class BuiltinsPlugin final : public sdk::Plugin
{
public:
    BuiltinsPlugin()
        : _help(
              {
                  .name = "help",
                  .summary = "List commands, or show the usage of one command",
                  .category = std::string(kBuiltinCategory),
                  .aliases = { "h" },
              },
              [](CLI::App& app, HelpArgs& args) {
                  app.add_option("command", args.command, "Command to describe")->type_name("COMMAND");
              },
              &RunHelp),
          _version(
              {
                  .name = "version",
                  .summary = "Show the version of pash and its SDK",
                  .category = std::string(kBuiltinCategory),
                  .aliases = { "ver" },
              },
              nullptr, &RunVersion),
          _plugins(
              {
                  .name = "plugins",
                  .summary = "List plugins: loaded, rejected, failed and untrusted",
                  .category = std::string(kBuiltinCategory),
                  .aliases = {},
              },
              nullptr, &RunPlugins)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "builtins", PASH_VERSION, "Commands built into pash" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_help);
        registrar.Add(_version);
        registrar.Add(_plugins);
    }

private:
    sdk::SimpleCommand<HelpArgs> _help;
    sdk::SimpleCommand<NoArgs> _version;
    sdk::SimpleCommand<NoArgs> _plugins;
};

} // namespace

cloader::Loadable* NewInstance(void* args)
{
    auto* handshake = static_cast<sdk::PashHandshake*>(args);
    if (!sdk::detail::Accept(handshake))
    {
        return nullptr;
    }
    sdk::Plugin* plugin = new BuiltinsPlugin();
    handshake->outPlugin = plugin;
    return plugin;
}

} // namespace pash::shell::builtins
