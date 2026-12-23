// ls: list the contents of a group (ARCHITECTURE.md §12.2).

#include <pash/console/Table.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace pash;

std::size_t Count(const core::Node& node)
{
    const core::Group* group = node.AsGroup();
    return group ? group->ChildCount() : node.AsEntry()->FieldCount();
}

/**
 * @brief How much a node holds, "3 fields" or "1 item", with the number right-aligned to `digits`.
 */
std::string Size(const core::Node& node, std::size_t digits)
{
    const std::size_t n = Count(node);
    std::string number = std::to_string(n);
    number.insert(0, digits - std::min(digits, number.size()), ' ');
    const char* unit = node.IsGroup() ? (n == 1 ? "item" : "items") : (n == 1 ? "field" : "fields");
    return number + " " + unit;
}

class LsCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("path", "Group to list (default: the current one), or an entry").Kind(sdk::ValueKind::Path);
        spec.Flag("long", "-l,--long", "One per line, with its kind and size");
        spec.Flag("one", "-1", "One name per line, even on a terminal");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        const auto given = args.Get("path");
        const core::Node& node = ctx.GetVault().Get(given ? session.Resolve(*given) : session.Cwd());

        // A group lists its children; an entry, like a file for ls, lists itself.
        std::vector<const core::Node*> nodes;
        if (const core::Group* group = node.AsGroup())
        {
            for (const core::Node& child : group->Children())
            {
                nodes.push_back(&child);
            }
        }
        else
        {
            nodes.push_back(&node);
        }

        if (!args.Flag("long"))
        {
            sdk::ui::PrintResults(ctx, nodes, { .onePerLine = args.Flag("one"), .fullPaths = false });
            return sdk::ExitCode::Ok;
        }

        std::vector<core::VaultPath> results;
        const bool numbers = sdk::ui::ShowsResultNumbers(ctx) && !nodes.empty();
        std::size_t digits = 1;
        for (const core::Node* child : nodes)
        {
            digits = std::max(digits, std::to_string(Count(*child)).size());
        }
        std::vector<console::Column> columns{ {}, {}, {} };
        if (numbers)
        {
            columns.insert(columns.begin(), { "", console::Align::Right });
        }
        console::Table table(std::move(columns));
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            const core::Node& child = *nodes[i];
            results.push_back(child.Path());
            std::vector<console::Cell> row{ console::Cell(child.IsGroup() ? "group" : "entry", console::styles::Muted),
                                            console::Cell(Size(child, digits)),
                                            console::Cell(sdk::ui::NodeLabel(child), sdk::ui::NodeStyle(child)) };
            if (numbers)
            {
                row.insert(row.begin(), console::Cell(sdk::ui::ResultTag(ctx, i), console::styles::Muted));
            }
            table.AddRow(std::move(row));
        }
        session.SetPathResults(std::move(results));
        table.Print(ctx.GetConsole().Out());
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "ls",
        .summary = "List the contents of a group; the first ten are $0 to $9",
        .category = std::string(sdk::category::Navigation),
        .aliases = { "l" },
        .access = sdk::Access::Read,
        .flags = sdk::CommandFlag::None,
    };
};

class LsPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "ls", PASH_VERSION, "List the contents of a group" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    LsCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(LsPlugin)
