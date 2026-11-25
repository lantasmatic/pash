// tree: show a group and everything under it (ARCHITECTURE.md §12.2).

#include <pash/console/Table.h>
#include <pash/sdk/sdk.h>

#include <cstdint>
#include <optional>
#include <ostream>
#include <string>

namespace
{

using namespace pash;

struct Counts
{
    std::size_t groups = 0;
    std::size_t entries = 0;
};

/**
 * @brief The children of a group as tree nodes, down to `levels` below it (no limit if nothing).
 */
void AddChildren(console::TreeNode& into, const core::Group& group, std::optional<std::int64_t> levels, bool groupsOnly,
                 Counts& counts)
{
    for (const core::Node& child : group.Children())
    {
        if (groupsOnly && !child.IsGroup())
        {
            continue;
        }
        console::TreeNode& node =
            into.children.emplace_back(console::TreeNode{ sdk::ui::NodeLabel(child), sdk::ui::NodeStyle(child), {} });
        if (const core::Group* sub = child.AsGroup())
        {
            ++counts.groups;
            if (!levels || *levels > 1)
            {
                AddChildren(node, *sub, levels ? std::optional(*levels - 1) : std::nullopt, groupsOnly, counts);
            }
        }
        else
        {
            ++counts.entries;
        }
    }
}

std::string Count(std::size_t n, const char* one, const char* many)
{
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

class TreeCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("group", "Group to show (default: the current one)").Kind(sdk::ValueKind::Group);
        spec.Option("level", "-L,--level", "Go no deeper than this many levels").Integer(1, 64).Placeholder("N");
        spec.Flag("groups", "-g,--groups", "Show groups only");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        const auto given = args.Get("group");
        const core::Group& group = ctx.GetVault().GetGroup(given ? session.Resolve(*given) : session.Cwd());
        const bool groupsOnly = args.Flag("groups");

        console::TreeNode root{ sdk::ui::PathLabel(group), console::styles::Group, {} };
        Counts counts;
        AddChildren(root, group, args.GetInteger("level"), groupsOnly, counts);

        console::Console& console = ctx.GetConsole();
        std::ostream& out = console.Out();
        console::PrintTree(out, root, { .unicode = console.Unicode() });
        out << '\n' << Count(counts.groups, "group", "groups");
        if (!groupsOnly)
        {
            out << ", " << Count(counts.entries, "entry", "entries");
        }
        out << '\n';
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "tree",
        .summary = "Show a group and everything under it",
        .category = std::string(sdk::category::Navigation),
        .aliases = {},
        .access = sdk::Access::Read,
        .flags = sdk::CommandFlag::None,
    };
};

class TreePlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "tree", PASH_VERSION, "Show a group as a tree" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    TreeCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(TreePlugin)
