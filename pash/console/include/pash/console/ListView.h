/**
 * @file ListView.h
 * @brief An inline list to move through with the arrow keys: what Choose() and forms such as `edit`'s are made of.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/Key.h"
#include "pash/console/Style.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console
{

class Console;

/**
 * @brief A piece of a line in one style. Its text is drawn as it is: escape untrusted parts (EscapeControls()).
 */
struct ListSpan
{
    std::string text;
    Style style;
};

/**
 * @brief A row of a ListView, or a line above or below the rows.
 */
struct ListLine
{
    std::vector<ListSpan> spans; ///< A "\n" in a span starts a new line, indented under the first.
    bool selectable = true;      ///< For rows: false for a line the selection skips, such as a blank one.
};

/**
 * @brief Rows drawn below the cursor, one of them selected, with lines above (a header) and below (a status, the
 * keys) that always stay in view. The caller handles every key the view does not.
 * @details
 * - Draws with the line editor's renderer, in raw mode, with the cursor on the selected row. A list longer than the
 *   window shows the part around the selection.
 * - The selected row starts with a marker (❯ or >); plain text, links and sensitive masks use styles::Selected.
 * - Suspend() erases the view, so that a prompt can ask in its place; the next NextKey() draws it again. The
 *   destructor erases it too.
 * - Needs a terminal with escape sequences: there is no way to redraw a list on any other.
 * @ingroup console_api
 */
class PASH_CONSOLE_API ListView
{
public:
    /**
     * @throws NoTerminalError If there is no terminal. Error If the terminal has no escape sequences.
     */
    explicit ListView(Console& console);
    ~ListView();

    ListView(const ListView&) = delete;
    ListView& operator=(const ListView&) = delete;

    void SetHeader(std::vector<ListLine> lines);

    /**
     * @brief Replace the rows. The selection stays at its index, moved to a row that can be selected.
     */
    void SetRows(std::vector<ListLine> rows);

    void SetFooter(std::vector<ListLine> lines);

    /**
     * @brief The selected row; 0 when there are no rows.
     */
    std::size_t Selected() const noexcept;

    /**
     * @brief Select a row: the nearest one that can be selected, at or after it, else before it.
     */
    void Select(std::size_t row) noexcept;

    /**
     * @brief Draw the view, then wait for a key it does not handle itself.
     * @details The view moves the selection with Up and Down (also Ctrl-P, Ctrl-N, k and j), which wrap around, with
     * Home and End, and with PageUp and PageDown; it follows the window's size. Up and Down with Alt or Shift are
     * returned, for the caller to move a row.
     * @return The key, or nothing if `timeout` passed without one.
     */
    std::optional<KeyEvent> NextKey(std::optional<std::chrono::milliseconds> timeout = std::nullopt);

    /**
     * @brief Erase the view and leave raw mode, so that a prompt can ask where it was.
     */
    void Suspend();

    /**
     * @brief Erase the view for good, and write `summary` (a line, escape sequences allowed) in its place, if any.
     */
    void Close(std::string_view summary = {});

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace pash::console
