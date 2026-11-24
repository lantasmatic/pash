#include "pash/console/Table.h"

#include "pash/console/Text.h"

#include <algorithm>
#include <ostream>

namespace pash::console
{

Table::Table(std::vector<Column> columns) : _columns(std::move(columns))
{
}

void Table::AddRow(std::vector<Cell> cells)
{
    _rows.push_back(std::move(cells));
}

std::size_t Table::Rows() const noexcept
{
    return _rows.size();
}

void Table::Print(std::ostream& out) const
{
    const bool header =
        std::any_of(_columns.begin(), _columns.end(), [](const Column& column) { return !column.header.empty(); });

    std::size_t count = _columns.size();
    for (const std::vector<Cell>& row : _rows)
    {
        count = std::max(count, row.size());
    }
    if (count == 0)
    {
        return;
    }

    // Escape every cell once, and measure it.
    std::vector<std::vector<std::string>> texts;
    std::vector<std::size_t> widths(count, 0);
    const auto measure = [&](std::vector<std::string>& into, std::size_t column, const std::string& text) {
        into.push_back(EscapeControls(text));
        widths[column] = std::max(widths[column], DisplayWidth(into.back()));
    };
    if (header)
    {
        std::vector<std::string>& line = texts.emplace_back();
        for (std::size_t i = 0; i < count; ++i)
        {
            measure(line, i, i < _columns.size() ? _columns[i].header : std::string());
        }
    }
    for (const std::vector<Cell>& row : _rows)
    {
        std::vector<std::string>& line = texts.emplace_back();
        for (std::size_t i = 0; i < count; ++i)
        {
            measure(line, i, i < row.size() ? row[i].text : std::string());
        }
    }

    const ColorDepth depth = ColorOf(out);
    for (std::size_t r = 0; r < texts.size(); ++r)
    {
        const bool isHeader = header && r == 0;
        const std::vector<Cell>* cells = isHeader ? nullptr : &_rows[r - (header ? 1 : 0)];
        std::string line;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::string& text = texts[r][i];
            const std::size_t padding = widths[i] - DisplayWidth(text);
            const bool last = i + 1 == count;
            const Align align = i < _columns.size() ? _columns[i].align : Align::Left;
            const Style style = isHeader ? styles::Strong : (i < cells->size() ? (*cells)[i].style : Style());
            if (align == Align::Right)
            {
                line.append(padding, ' ');
            }
            line += Paint(text, style, depth);
            if (align == Align::Left && !last)
            {
                line.append(padding, ' ');
            }
            if (!last)
            {
                line += "  ";
            }
        }
        while (!line.empty() && line.back() == ' ')
        {
            line.pop_back();
        }
        out << line << '\n';
    }
}

namespace
{

void PrintChildren(std::ostream& out, const TreeNode& node, const std::string& indent, const TreeOptions& options,
                   ColorDepth depth)
{
    const char* branch = options.unicode ? "\xE2\x94\x9C\xE2\x94\x80\xE2\x94\x80 " : "|-- "; // ├──
    const char* corner = options.unicode ? "\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80 " : "`-- "; // └──
    const char* pipe = options.unicode ? "\xE2\x94\x82   " : "|   ";                         // │
    for (std::size_t i = 0; i < node.children.size(); ++i)
    {
        const TreeNode& child = node.children[i];
        const bool last = i + 1 == node.children.size();
        out << indent << (last ? corner : branch) << Paint(EscapeControls(child.label), child.style, depth) << '\n';
        PrintChildren(out, child, indent + (last ? "    " : pipe), options, depth);
    }
}

} // namespace

void PrintTree(std::ostream& out, const TreeNode& root, const TreeOptions& options)
{
    const ColorDepth depth = ColorOf(out);
    out << Paint(EscapeControls(root.label), root.style, depth) << '\n';
    PrintChildren(out, root, "", options, depth);
}

} // namespace pash::console
