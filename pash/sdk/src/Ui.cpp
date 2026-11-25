#include "pash/sdk/Ui.h"

#include "pash/sdk/Context.h"

#include <pash/console/Secret.h>
#include <pash/console/Table.h>
#include <pash/console/Terminal.h>
#include <pash/console/Text.h>

#include <algorithm>
#include <ostream>
#include <string_view>
#include <vector>

namespace pash::sdk::ui
{

console::Style NodeStyle(const core::Node& node) noexcept
{
    return node.IsGroup() ? console::styles::Group : console::styles::Entry;
}

std::string NodeLabel(const core::Node& node)
{
    if (!node.Parent())
    {
        return "/";
    }
    std::string label = console::EscapeControls(node.Name());
    if (node.IsGroup())
    {
        label += '/';
    }
    return label;
}

std::string PathLabel(const core::Node& node)
{
    std::string label = console::EscapeControls(node.Path().ToString());
    if (node.IsGroup() && node.Parent())
    {
        label += '/';
    }
    return label;
}

bool ShowsResultNumbers(Context& ctx)
{
    return ctx.GetSession().IsInteractive() && ctx.GetConsole().OutIsTerminal();
}

std::string ResultTag(Context& ctx, std::size_t index)
{
    return index < kResultCount && ShowsResultNumbers(ctx) ? "$" + std::to_string(index) : std::string();
}

std::size_t OutputWidth(Context& ctx)
{
    console::Console& console = ctx.GetConsole();
    if (console.OutIsTerminal())
    {
        if (console::Terminal* terminal = console.GetTerminal())
        {
            return std::max<std::size_t>(terminal->Size().columns, 1);
        }
    }
    return 80;
}

void PrintResults(Context& ctx, std::span<const core::Node* const> nodes, const ResultOptions& options)
{
    std::vector<core::VaultPath> results;
    results.reserve(nodes.size());
    for (const core::Node* node : nodes)
    {
        results.push_back(node->Path());
    }
    ctx.GetSession().SetResults(std::move(results));

    console::Console& console = ctx.GetConsole();
    std::ostream& out = console.Out();
    std::vector<console::ColumnItem> items;
    items.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i)
    {
        const core::Node& node = *nodes[i];
        items.push_back({ ResultTag(ctx, i),
                          console::Cell(options.fullPaths ? PathLabel(node) : NodeLabel(node), NodeStyle(node)) });
    }
    // Columns only for a person at a terminal; a pipe gets one name per line.
    const std::size_t width = console.OutIsTerminal() && !options.onePerLine ? OutputWidth(ctx) : 0;
    console::PrintColumns(out, items, width);
}

void PrintValues(Context& ctx, std::span<const std::string_view> values)
{
    ctx.GetSession().SetValueResults(values.first(std::min(values.size(), kResultCount)));

    console::Console& console = ctx.GetConsole();
    std::ostream& out = console.Out();
    const console::ColorDepth depth = console::ColorOf(out);
    std::size_t tagWidth = 0;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        tagWidth = std::max(tagWidth, ResultTag(ctx, i).size());
    }
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (tagWidth > 0)
        {
            const std::string tag = ResultTag(ctx, i);
            out << std::string(tagWidth - tag.size(), ' ') << console::Paint(tag, console::styles::Muted, depth) << ' ';
        }
        if (console.OutIsTerminal())
        {
            out << console::EscapeControls(values[i]) << '\n';
        }
        else
        {
            out << values[i] << '\n';
        }
    }
}

void PrintEntry(Context& ctx, const core::Entry& entry, bool show)
{
    std::ostream& out = ctx.GetConsole().Out();
    const console::ColorDepth depth = console::ColorOf(out);
    out << console::Paint(PathLabel(entry), console::styles::Entry, depth) << '\n';

    const std::span<const core::Field> fields = entry.Fields();
    if (fields.empty())
    {
        out << "  " << console::Paint("(no fields)", console::styles::Muted, depth) << '\n';
        return;
    }
    std::size_t nameWidth = 0;
    std::vector<std::string> names;
    for (const core::Field& field : fields)
    {
        names.push_back(console::EscapeControls(field.name));
        nameWidth = std::max(nameWidth, console::DisplayWidth(names.back()));
    }
    const std::string indent(2 + nameWidth + 2, ' ');
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        const core::Field& field = fields[i];
        out << "  " << console::Paint(names[i], console::styles::Field, depth);
        const bool masked = field.sensitive && !show;
        const std::string value =
            masked ? std::string(console::Mask(field.value)) : console::EscapeControls(field.value, true);
        if (value.empty())
        {
            out << '\n';
            continue;
        }
        out << std::string(nameWidth - console::DisplayWidth(names[i]) + 2, ' ');
        if (masked)
        {
            out << console::Paint(value, console::styles::Sensitive, depth) << '\n';
            continue;
        }
        // Each line of a long value under the one before it.
        std::string_view rest = value;
        for (bool first = true;; first = false)
        {
            const std::size_t end = rest.find('\n');
            out << (first ? "" : indent) << rest.substr(0, end) << '\n';
            if (end == std::string_view::npos)
            {
                break;
            }
            rest.remove_prefix(end + 1);
        }
    }
}

} // namespace pash::sdk::ui
