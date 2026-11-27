// help, version and plugins.

#include "ArgParser.h"
#include "ContextImpl.h"
#include "Dispatcher.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/console/Text.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <map>
#include <ostream>
#include <string>
#include <vector>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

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

/**
 * @brief The notes `help` shows after a command: what it needs, and where it works.
 */
std::vector<std::string> Notes(const RegisteredCommand& entry, DispatchMode mode)
{
    std::vector<std::string> notes;
    if (std::string access = DescribeAccess(entry.access); !access.empty())
    {
        notes.push_back(std::move(access));
    }
    if ((entry.flags & sdk::CommandFlag::ReplOnly) && !mode.Interactive())
    {
        notes.emplace_back("interactive shell only");
    }
    if (entry.flags & sdk::CommandFlag::Interactive)
    {
        notes.emplace_back("needs a terminal");
    }
    if (entry.flags & sdk::CommandFlag::Destructive)
    {
        notes.emplace_back("asks to confirm");
    }
    return notes;
}

std::string Join(const std::vector<std::string>& items, std::string_view separator)
{
    std::string text;
    for (const std::string& item : items)
    {
        if (!text.empty())
        {
            text += separator;
        }
        text += item;
    }
    return text;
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

ExitCode ShowCommandHelp(sdk::Context& ctx, const Shell& shell, const std::string& name, DispatchMode mode)
{
    const RegisteredCommand* entry = shell.Registry().Find(name);
    if (!entry || entry->hidden || !Dispatcher::Offered(*entry, mode))
    {
        const auto suggestion = shell.Registry().Suggest(name);
        throw sdk::Error(ExitCode::Usage, "unknown command '" + console::EscapeControls(name) + "'",
                         suggestion ? "did you mean '" + *suggestion + "'?" : "run 'help' to list commands");
    }

    // Rendered from the spec the registry keeps, so no plugin code runs apart from Info().
    const sdk::CommandInfo& info = entry->command->Info();
    const std::string text = Help(entry->spec, "pash " + info.name, info.summary);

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
    if (const std::vector<std::string> notes = Notes(*entry, mode); !notes.empty())
    {
        out << "Notes:   " << Join(notes, ", ") << '\n';
    }
    out << "Plugin:  " << entry->plugin << '\n';
    return ExitCode::Ok;
}

ExitCode ShowOverview(sdk::Context& ctx, const Shell& shell, DispatchMode mode)
{
    // Group by category: the usual headings first (kCategoryOrder), then the others alphabetically.
    std::map<std::string, std::vector<const RegisteredCommand*>, std::less<>> categories;
    std::size_t width = 0;
    for (const RegisteredCommand* entry : shell.Registry().Commands())
    {
        if (entry->hidden || !Dispatcher::Offered(*entry, mode))
        {
            continue;
        }
        const sdk::CommandInfo& info = entry->command->Info();
        categories[info.category.empty() ? std::string("Other") : info.category].push_back(entry);
        width = std::max(width, NamesOf(*entry).size());
    }

    std::ostream& out = ctx.GetConsole().Out();
    if (mode.kind == DispatchMode::Kind::Nested)
    {
        out << "Commands of this nested shell:\n";
    }
    else if (mode.kind == DispatchMode::Kind::Repl)
    {
        out << "Usage: COMMAND [ARGS...]\n";
    }
    else
    {
        out << "Usage: pash [OPTIONS] COMMAND [ARGS...]\n";
    }

    auto printCategory = [&](const std::string& category, const std::vector<const RegisteredCommand*>& entries) {
        out << '\n' << category << ":\n";
        for (const RegisteredCommand* entry : entries)
        {
            const sdk::CommandInfo& info = entry->command->Info();
            out << "  " << std::left << std::setw(static_cast<int>(width)) << NamesOf(*entry) << "  " << info.summary;
            if (const std::vector<std::string> notes = Notes(*entry, mode); !notes.empty())
            {
                out << " [" << Join(notes, ", ") << "]";
            }
            out << '\n';
        }
    };

    for (const std::string_view category : kCategoryOrder)
    {
        if (const auto it = categories.find(category); it != categories.end())
        {
            printCategory(it->first, it->second);
        }
    }
    for (const auto& [category, entries] : categories)
    {
        if (std::find(kCategoryOrder.begin(), kCategoryOrder.end(), category) == kCategoryOrder.end())
        {
            printCategory(category, entries);
        }
    }

    switch (mode.kind)
    {
    case DispatchMode::Kind::Nested:
        out << "\nRun 'help COMMAND' for the usage of a command, and 'exit' to leave this shell.\n";
        break;
    case DispatchMode::Kind::Repl:
        out << "\nRun 'help COMMAND' for the usage of a command.\n";
        break;
    case DispatchMode::Kind::OneShot:
        out << "\nRun 'pash help COMMAND' for the usage of a command, and 'pash --help' for global options.\n";
        break;
    }

    const auto& records = shell.Plugins().Records();
    const auto failed =
        std::count_if(records.begin(), records.end(), [](const PluginRecord& record) { return record.Failed(); });
    if (failed > 0)
    {
        out << failed << " plugin(s) could not be loaded; run 'pash plugins' for details.\n";
    }
    // Like `pash --help`, pash's own help ends with the copyright; a nested shell's is about its commands only.
    if (mode.kind != DispatchMode::Kind::Nested)
    {
        out << '\n' << PASH_COPYRIGHT << '\n';
    }
    return ExitCode::Ok;
}

} // namespace

// ---------- help

HelpCommand::HelpCommand()
    : BuiltinCommand("help", category::Shell, "List commands, or show the usage of one command", { "h" },
                     sdk::Access::None, sdk::CommandFlag::EntryScoped)
{
}

void HelpCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("command", "Command to describe").Kind(sdk::ValueKind::Command);
}

ExitCode HelpCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    ContextImpl& context = ContextImpl::From(ctx);
    const Shell& shell = context.GetShell();
    const auto command = args.Get("command");
    return command ? ShowCommandHelp(ctx, shell, std::string(*command), context.Mode())
                   : ShowOverview(ctx, shell, context.Mode());
}

// ---------- version

VersionCommand::VersionCommand()
    : BuiltinCommand("version", category::Shell, "Show the version of pash and its SDK", { "ver" })
{
}

ExitCode VersionCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    ctx.GetConsole().Out() << Shell::VersionText() << '\n';
    return ExitCode::Ok;
}

// ---------- plugins

PluginsCommand::PluginsCommand()
    : BuiltinCommand("plugins", category::Shell, "List plugins: loaded, rejected, failed, untrusted and disabled", {})
{
}

ExitCode PluginsCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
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

} // namespace pash::shell::builtins
