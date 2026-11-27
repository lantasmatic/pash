/**
 * @file Table.h
 * @brief Text in aligned columns, and trees.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/Style.h"

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <span>
#include <string>
#include <vector>

namespace pash::console
{

enum class Align : std::uint8_t
{
    Left,
    Right,
};

/**
 * @brief A column of a Table.
 */
struct Column
{
    std::string header; ///< Shown in bold above the column. The header row is left out if every header is empty.
    Align align = Align::Left;
};

/**
 * @brief A cell of a Table.
 */
struct Cell
{
    std::string text;
    Style style;

    Cell() = default;

    Cell(std::string text, Style style = {}) : text(std::move(text)), style(style)
    {
    }

    Cell(const char* text, Style style = {}) : text(text), style(style)
    {
    }
};

/**
 * @brief Rows of cells printed in columns aligned by display width (so CJK text lines up), two spaces apart.
 * @details Cell text goes through EscapeControls(), so vault data cannot drive the terminal; line breaks in a
 * cell show as `^J`. Styles are used only if the stream has color (Style.h). The last column is not padded.
 */
class PASH_CONSOLE_API Table
{
public:
    explicit Table(std::vector<Column> columns = {});

    /**
     * @brief Add a row. Missing cells are empty; cells beyond the columns get columns of their own.
     */
    void AddRow(std::vector<Cell> cells);

    std::size_t Rows() const noexcept;

    void Print(std::ostream& out) const;

private:
    std::vector<Column> _columns;
    std::vector<std::vector<Cell>> _rows;
};

/**
 * @brief An item of PrintColumns(): a cell, after an optional tag shown dim, such as "$1".
 */
struct ColumnItem
{
    std::string tag; ///< Right-aligned to the widest tag, then a space. Empty: none.
    Cell cell;
};

/**
 * @brief Settings of PrintColumns().
 */
struct ColumnOptions
{
    std::size_t indent = 0;    ///< Spaces before every line, counted in the width.
    std::size_t cellWidth = 0; ///< The narrowest a column may be. The same for several lists lines them all up.
};

/**
 * @brief Print items in columns, the way `ls` does on a terminal: down the first column, then the next, in as few
 * rows as fit in `width`, two spaces apart.
 * @details Text goes through EscapeControls(), and styles are used only if the stream has color (Style.h). Items
 * wider than `width` end up one per line.
 */
PASH_CONSOLE_API void PrintColumns(std::ostream& out, std::span<const ColumnItem> items, std::size_t width,
                                   const ColumnOptions& options = {});

/**
 * @brief A node of a tree to print.
 */
struct TreeNode
{
    std::string label;
    Style style;
    std::vector<TreeNode> children;
};

/**
 * @brief Settings of PrintTree().
 */
struct TreeOptions
{
    bool unicode = true; ///< Box-drawing lines; false for ASCII (`|--`, `` `-- ``).
};

/**
 * @brief Print a tree like the `tree` command: the root's label, then its children indented below it.
 * @details Labels go through EscapeControls(); styles are used only if the stream has color.
 */
PASH_CONSOLE_API void PrintTree(std::ostream& out, const TreeNode& root, const TreeOptions& options = {});

} // namespace pash::console
