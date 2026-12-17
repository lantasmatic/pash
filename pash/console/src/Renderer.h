/**
 * @file Renderer.h
 * @brief Drawing editable frames (a prompt and the text after it) on the terminal, and redrawing them in place.
 */

#pragma once

#include "pash/console/Style.h"
#include "pash/console/Terminal.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console::detail
{

/**
 * @brief A cell on the screen, relative to the top-left corner of a frame.
 */
struct ScreenCell
{
    std::size_t row = 0;
    std::size_t column = 0;

    friend bool operator==(const ScreenCell&, const ScreenCell&) = default;
};

/**
 * @brief One screen row of a frame.
 */
struct FrameRow
{
    std::string bytes;      ///< What to write for this row, escape sequences included.
    std::size_t width = 0;  ///< Cells used.
    bool hardBreak = false; ///< The row ends with a line break; otherwise the next row continues it (wrapping).
    std::string prefix;     ///< Escape sequences that restore the style in effect where the row starts.
};

/**
 * @brief A laid-out frame: its rows, where the cursor goes, and where each character of the content went.
 */
struct Frame
{
    struct Position
    {
        std::size_t offset; ///< A byte offset into the content.
        ScreenCell cell;    ///< Where the character at that offset is drawn (or the cursor goes, at the end).
    };

    std::vector<FrameRow> rows;
    ScreenCell cursor;               ///< May be one row past the last: the cursor needs a row of its own.
    std::vector<Position> positions; ///< In offset order.

    /// Where a content offset is drawn, if it was laid out.
    std::optional<ScreenCell> CellOf(std::size_t offset) const noexcept;

    /// The content offset closest to a cell on a row: the last one not right of the column.
    std::optional<std::size_t> OffsetAt(std::size_t row, std::size_t column) const noexcept;
};

/**
 * @brief Splits a frame into screen rows exactly as the terminal will wrap it.
 * @details Text is placed one code point at a time with its terminal width (Text.h). A wide character that does
 * not fit at the end of a row moves to the next one, and the row is padded with a space, so every terminal wraps
 * it the same way. Rows are written one after another and wrap by themselves: no line break is inserted, which
 * keeps copying from the scrollback and reflowing on resize working.
 */
class FrameLayout
{
public:
    /// A base offset for text whose positions are not recorded (hints, masks).
    static constexpr std::size_t kUntracked = static_cast<std::size_t>(-1);

    explicit FrameLayout(std::size_t columns, ColorDepth depth = ColorDepth::None);

    /**
     * @brief Prompt text: escape sequences and `\x01…\x02` regions are written but take no cells; the markers are
     * not written.
     */
    void AddRaw(std::string_view text);

    /**
     * @brief Content: control characters are shown as `^X` (C1 controls as `\u0080`), `\n` breaks the line if
     * `lineBreaks` is true. Positions are recorded for offsets starting at `base`, unless it is kUntracked.
     */
    void AddText(std::string_view text, const Style& style = {}, std::size_t base = 0, bool lineBreaks = false);

    /**
     * @brief A line break.
     */
    void LineBreak();

    /**
     * @brief Put the cursor where the next character goes.
     */
    void MarkCursor();

    /**
     * @brief Finish the layout. Without MarkCursor(), the cursor goes after the last character.
     */
    Frame Finish();

private:
    struct Pending
    {
        bool cursor;
        std::size_t offset;
    };

    void Place(std::string_view bytes, std::size_t width);
    void Wrap(std::size_t width);
    void NewRow(bool hard);
    void Resolve(ScreenCell cell);
    ScreenCell Here() const noexcept;
    void TrackRawEscape(std::string_view sequence);

    std::size_t _columns;
    ColorDepth _depth;
    Frame _frame;
    FrameRow _row;
    std::vector<Pending> _pending;
    bool _cursorSet = false;
    std::string _rawStyle;  // SGR sequences from prompt text since the last reset
    std::string _textStyle; // SGR sequence of the content span being laid out
};

/**
 * @brief Draws frames and keeps track of where the last one is, so the next one replaces it.
 * @details The renderer only moves the cursor relative to where it left it: up to the frame's first row, then
 * clear to the end of the screen and write the new frame. A frame taller than the window is drawn as a window of
 * rows around the cursor.
 */
class Renderer
{
public:
    explicit Renderer(Terminal& terminal, ColorDepth depth = ColorDepth::None);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /**
     * @brief Wipe the escape sequences written for each frame: the frames show a secret.
     */
    void SetSensitive(bool sensitive) noexcept;

    /**
     * @brief Start a new frame on the current line.
     * @param size The terminal's size, in columns and rows.
     * @param prefix Prompt lines written once above the frame, each ending with "\n".
     * @param markPartialLine Keep a partial line of earlier output visible (zsh's PROMPT_SP): if the cursor is not
     * at the start of a line, the frame starts on the next one.
     */
    void Begin(TerminalSize size, std::string_view prefix, bool markPartialLine = true);

    /**
     * @brief Draw a frame in place of the previous one.
     * @param frame The frame to draw.
     * @param size The terminal's size, in columns and rows.
     * @param viewport Show only the rows around the cursor when the frame is taller than the window.
     */
    void Draw(const Frame& frame, TerminalSize size, bool viewport = true);

    /**
     * @brief The window changed size. Estimates where the drawn frame is now, assuming the terminal re-wrapped it.
     */
    void Resized(TerminalSize size) noexcept;

    /**
     * @brief Move below the frame, write `suffix` after its last character, and start a new line. The frame stays
     * on the screen and the next Draw() starts a new one.
     */
    void Finish(std::string_view suffix = {});

    /**
     * @brief Erase the frame and leave the cursor where it started.
     */
    void Erase();

    /**
     * @brief Clear the screen and write the prompt lines again at the top.
     */
    void ClearScreen(std::string_view prefix);

    /**
     * @brief Write lines below the current frame (a completion list), then start a fresh frame under them.
     */
    void WriteBelow(std::string_view lines);

private:
    void Send(std::string& bytes);

    Terminal& _terminal;
    ColorDepth _depth;
    bool _sensitive = false;
    bool _drawn = false;
    std::size_t _cursorRow = 0; // the cursor's row, counted from the frame's first drawn row
    std::size_t _endRow = 0;    // the last drawn row
    std::size_t _endWidth = 0;  // cells used on the last drawn row
    std::size_t _columns = 80;
    std::vector<FrameRow> _drawnRows; // widths and breaks of the drawn rows, for Resized()
    ScreenCell _drawnCursor;
};

/**
 * @brief Write a prompt's lines before the last one, which are drawn once above the frame: markers stripped, line
 * breaks as "\r\n".
 */
std::string PrefixBytes(std::string_view prefix);

} // namespace pash::console::detail
