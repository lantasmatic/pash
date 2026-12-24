// help, version, issue and plugins.

#include "ArgParser.h"
#include "BuildConfig.h"
#include "ContextImpl.h"
#include "Dispatcher.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <ostream>
#include <string>
#include <string_view>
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
 * @brief The notes `help COMMAND` shows: what the command needs, and where it works.
 */
std::vector<std::string> Notes(const RegisteredCommand& entry, DispatchMode mode)
{
    std::vector<std::string> notes;
    if (std::string access = DescribeAccess(entry.access); !access.empty())
    {
        notes.push_back(std::move(access));
    }
    if (entry.flags & sdk::CommandFlag::Reauth)
    {
        notes.emplace_back("asks for the master password");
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

/**
 * @brief Whether a command can run now, as the overview of `help` marks it (ARCHITECTURE.md §4.3).
 */
enum class Readiness : std::uint8_t
{
    Ready,         ///< Runs as it is.
    NeedsPassword, ///< Asks for the master password first.
    Unavailable,   ///< Cannot run here: interactive shell only, needs a terminal, or needs a profile and none resolves.
};

/**
 * @brief What decides the Readiness of every command, the same for all of them.
 */
struct HelpState
{
    DispatchMode mode;
    bool terminal = false; ///< A user at a terminal (Console::IsInteractive()).
    bool profile = false;  ///< A profile resolves.
    bool unlocked = false; ///< The vault is unlocked.
};

/**
 * @brief From what the command declared, so no plugin code runs. A command that needs more for some arguments
 * (Command::Required(), Command::Flags()) is shown with what it always needs.
 */
Readiness ReadinessOf(const RegisteredCommand& entry, const HelpState& state)
{
    const bool reauth = (entry.flags & sdk::CommandFlag::Reauth) != 0;
    if ((entry.flags & sdk::CommandFlag::ReplOnly) && !state.mode.Interactive())
    {
        return Readiness::Unavailable;
    }
    if ((entry.flags & sdk::CommandFlag::Interactive) && !state.terminal)
    {
        return Readiness::Unavailable;
    }
    if ((entry.access != sdk::Access::None || reauth) && !state.profile)
    {
        return Readiness::Unavailable;
    }
    if (reauth || (entry.access >= sdk::Access::Read && !state.unlocked))
    {
        return Readiness::NeedsPassword;
    }
    return Readiness::Ready;
}

bool ResolvesProfile(const SessionImpl& session)
{
    try
    {
        (void)session.RequireProfile(session.ResolveProfile());
        return true;
    }
    catch (const sdk::Error&)
    {
        return false;
    }
    catch (const core::Error&)
    {
        return false;
    }
}

constexpr console::Style kNeedsPassword = console::Style().Fg(console::color::Yellow);
constexpr console::Style kUnavailable = console::styles::Muted;

/**
 * @brief A command's name in the overview: colored by its readiness, or, without color, marked with symbols.
 */
console::Cell Label(const std::string& name, Readiness readiness, bool symbols)
{
    switch (readiness)
    {
    case Readiness::Ready:
        break;
    case Readiness::NeedsPassword:
        return console::Cell(symbols ? name + "*" : name, kNeedsPassword);
    case Readiness::Unavailable:
        return console::Cell(symbols ? "(" + name + ")" : name, kUnavailable);
    }
    return console::Cell(name);
}

/**
 * @brief What the marks of the overview mean, for those it shows; nothing if it shows none.
 */
void PrintLegend(std::ostream& out, bool needsPassword, bool unavailable, bool symbols)
{
    if (needsPassword)
    {
        if (symbols)
        {
            out << "* asks for the master password";
        }
        else
        {
            out << console::Styled{ "yellow", kNeedsPassword } << ": asks for the master password";
        }
    }
    if (unavailable)
    {
        if (needsPassword)
        {
            out << "   ";
        }
        if (symbols)
        {
            out << "(name) not available here";
        }
        else
        {
            out << console::Styled{ "dimmed", kUnavailable } << ": not available here";
        }
    }
    if (needsPassword || unavailable)
    {
        out << '\n';
    }
}

ExitCode ShowOverview(sdk::Context& ctx, const Shell& shell, DispatchMode mode)
{
    std::ostream& out = ctx.GetConsole().Out();
    const SessionImpl& session = ContextImpl::From(ctx).GetSessionImpl();
    const HelpState state{ .mode = mode,
                           .terminal = ctx.GetConsole().IsInteractive(),
                           .profile = ResolvesProfile(session),
                           .unlocked = session.IsUnlocked() };
    const bool symbols = console::ColorOf(out) == console::ColorDepth::None;

    // Names only, sorted, grouped by category: the usual headings first (kCategoryOrder), then the others
    // alphabetically. Descriptions are for `help COMMAND`.
    std::vector<const RegisteredCommand*> entries = shell.Registry().Commands();
    std::sort(entries.begin(), entries.end(),
              [](const RegisteredCommand* a, const RegisteredCommand* b) { return a->name < b->name; });
    std::map<std::string, std::vector<console::ColumnItem>, std::less<>> categories;
    std::size_t cellWidth = 0;
    bool needsPassword = false;
    bool unavailable = false;
    for (const RegisteredCommand* entry : entries)
    {
        if (entry->hidden || !Dispatcher::Offered(*entry, mode))
        {
            continue;
        }
        const Readiness readiness = ReadinessOf(*entry, state);
        needsPassword = needsPassword || readiness == Readiness::NeedsPassword;
        unavailable = unavailable || readiness == Readiness::Unavailable;
        console::Cell label = Label(entry->name, readiness, symbols);
        cellWidth = std::max(cellWidth, console::DisplayWidth(console::EscapeControls(label.text)));
        const sdk::CommandInfo& info = entry->command->Info();
        categories[info.category.empty() ? std::string("Other") : info.category].push_back({ {}, std::move(label) });
    }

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

    // Every heading gets the same columns, as wide as the widest name, so the names line up from one to the next.
    const std::size_t width = sdk::ui::OutputWidth(ctx);
    const console::ColumnOptions columns{ .indent = 2, .cellWidth = cellWidth };
    auto printCategory = [&](const std::string& category, const std::vector<console::ColumnItem>& items) {
        out << '\n' << category << ":\n";
        console::PrintColumns(out, items, width, columns);
    };

    for (const std::string_view category : kCategoryOrder)
    {
        if (const auto it = categories.find(category); it != categories.end())
        {
            printCategory(it->first, it->second);
        }
    }
    for (const auto& [category, items] : categories)
    {
        if (std::find(kCategoryOrder.begin(), kCategoryOrder.end(), category) == kCategoryOrder.end())
        {
            printCategory(category, items);
        }
    }

    out << '\n';
    PrintLegend(out, needsPassword, unavailable, symbols);
    switch (mode.kind)
    {
    case DispatchMode::Kind::Nested:
        out << "Run 'help COMMAND' for the usage of a command, and 'exit' to leave this shell.\n";
        break;
    case DispatchMode::Kind::Repl:
        out << "Run 'help COMMAND' for the usage of a command.\n";
        break;
    case DispatchMode::Kind::OneShot:
        out << "Run 'pash help COMMAND' for the usage of a command, and 'pash --help' for global options.\n";
        break;
    }

    const auto& records = shell.Plugins().Records();
    const auto failed =
        std::count_if(records.begin(), records.end(), [](const PluginRecord& record) { return record.Failed(); });
    if (failed > 0)
    {
        out << failed << " plugin(s) could not be loaded; run 'pash plugins' for details.\n";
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
    const auto result = command ? ShowCommandHelp(ctx, shell, std::string(*command), context.Mode())
                                : ShowOverview(ctx, shell, context.Mode());
    ctx.GetConsole().Out() << '\n' << console::LinkedText{ Shell::kDocumentationHint } << '\n';
    return result;
}

// ---------- version

VersionCommand::VersionCommand()
    : BuiltinCommand("version", category::Shell, "Show the version of pash and its SDK", { "ver" })
{
}

ExitCode VersionCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    ctx.GetConsole().Out() << console::LinkedText{ Shell::VersionText() } << '\n';
    return ExitCode::Ok;
}

// ---------- issue

IssueCommand::IssueCommand()
    : BuiltinCommand("issue", category::Shell, "Show how to report a bug or suggest a feature on GitHub", {})
{
}

ExitCode IssueCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    constexpr std::string_view bug = "https://github.com/" PASH_GITHUB_REPOSITORY "/issues/new?template=bug_report.yml";
    constexpr std::string_view feature =
        "https://github.com/" PASH_GITHUB_REPOSITORY "/issues/new?template=feature_request.yml";
    ctx.GetConsole().Out()
        << "Kindly search existing issues before opening a new one.\n\n"
        << console::Styled{ "GitHub issues are public.", console::styles::Warning } << " Use made-up data.\n"
        << console::Styled{ "Never share passwords, vault files, backups, signing keys or private paths.",
                            console::styles::Error }
        << "\nKeep sensitive vulnerability details out of public issues.\n\n"
        << console::Styled{ "Create a clean environment:", console::styles::Strong } << '\n'
        << "In an empty folder, start pash with test config and test vault, e.g.\n"
           "  pash --config ./test.conf --home ./test-data\n\n"
        << console::Styled{ "Report a bug:", console::styles::Strong } << '\n'
        << "Give steps to reproduce the bug, what you expected and what happened.\n"
           "Include your OS, terminal, installation method and pash --version output.\n"
        << console::LinkedText{ bug } << "\n\n"
        << console::Styled{ "Suggest a feature:", console::styles::Strong } << '\n'
        << "Describe what you want to do and how pash could help. An example command\n"
           "and its expected output can make the idea clearer.\n"
        << console::LinkedText{ feature } << '\n';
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

    const auto& records = shell.Plugins().Records();
    const std::size_t width = ctx.GetConsole().OutIsTerminal() ? sdk::ui::OutputWidth(ctx) : 0;
    constexpr std::size_t statusWidth = 10;
    std::size_t nameWidth = 0;
    std::size_t versionWidth = 8;
    for (const PluginRecord& record : records)
    {
        nameWidth = std::max(nameWidth, console::DisplayWidth(record.name));
        versionWidth = std::max(versionWidth, console::DisplayWidth(record.version));
    }

    const std::size_t pathColumn = statusWidth + nameWidth + 2 + versionWidth + 2;
    const std::string indent(statusWidth, ' ');
    for (const PluginRecord& record : records)
    {
        const std::string_view status = ToString(record.status);
        const std::string_view version = record.version.empty() ? "-" : std::string_view(record.version);
        out << status << std::string(statusWidth - status.size(), ' ') << record.name
            << std::string(nameWidth - console::DisplayWidth(record.name) + 2, ' ') << version;

        std::string location = "(built-in)";
        if (!record.builtin)
        {
            const auto path = record.path.u8string();
            location = console::EscapeControls(std::string(path.begin(), path.end()));
        }
        if (record.builtin || pathColumn + console::DisplayWidth(location) <= width)
        {
            out << std::string(versionWidth - console::DisplayWidth(version) + 2, ' ');
        }
        else
        {
            out << '\n' << indent;
        }
        out << location;

        if (!record.reason.empty())
        {
            out << "\n";
            out << indent << console::Styled{ record.reason, console::styles::Error };
        }
        out << '\n';
        for (const std::string& warning : record.warnings)
        {
            out << indent << console::Styled{ "warning:", console::styles::Warning } << ' ' << warning << '\n';
        }
    }
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
