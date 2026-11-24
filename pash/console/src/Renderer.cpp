#include "Renderer.h"

#include "pash/console/Text.h"

#include "Wipe.h"

#include <algorithm>

namespace pash::console::detail
{

namespace
{

constexpr std::size_t kMinColumns = 2;

std::string Csi(std::size_t count, char final)
{
    return "\x1b[" + std::to_string(count) + final;
}

bool IsSgr(std::string_view sequence) noexcept
{
    return sequence.size() >= 3 && sequence[1] == '[' && sequence.back() == 'm';
}

} // namespace

std::optional<ScreenCell> Frame::CellOf(std::size_t offset) const noexcept
{
    const auto it =
        std::lower_bound(positions.begin(), positions.end(), offset,
                         [](const Position& position, std::size_t value) { return position.offset < value; });
    if (it == positions.end() || it->offset != offset)
    {
        return std::nullopt;
    }
    return it->cell;
}

std::optional<std::size_t> Frame::OffsetAt(std::size_t row, std::size_t column) const noexcept
{
    std::optional<std::size_t> best;
    std::size_t bestColumn = 0;
    std::optional<std::size_t> firstOnRow;
    std::size_t firstColumn = 0;
    for (const Position& position : positions)
    {
        if (position.cell.row != row)
        {
            continue;
        }
        if (!firstOnRow || position.cell.column < firstColumn)
        {
            firstOnRow = position.offset;
            firstColumn = position.cell.column;
        }
        if (position.cell.column <= column && (!best || position.cell.column > bestColumn))
        {
            best = position.offset;
            bestColumn = position.cell.column;
        }
    }
    return best ? best : firstOnRow;
}

// ---------- FrameLayout

FrameLayout::FrameLayout(std::size_t columns, ColorDepth depth)
    : _columns(std::max(columns, kMinColumns)), _depth(depth)
{
}

void FrameLayout::AddRaw(std::string_view text)
{
    std::size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == '\x1b')
        {
            const std::size_t length = EscapeSequenceLength(text.substr(i));
            const std::string_view sequence = text.substr(i, length);
            _row.bytes += sequence;
            TrackRawEscape(sequence);
            i += length;
        }
        else if (c == kZeroWidthStart)
        {
            const std::size_t end = text.find(kZeroWidthEnd, i + 1);
            const std::size_t stop = end == std::string_view::npos ? text.size() : end;
            const std::string_view region = text.substr(i + 1, stop - i - 1);
            _row.bytes += region;
            for (std::size_t j = 0; j < region.size();)
            {
                const std::size_t length = region[j] == '\x1b' ? EscapeSequenceLength(region.substr(j)) : 1;
                if (region[j] == '\x1b')
                {
                    TrackRawEscape(region.substr(j, length));
                }
                j += length;
            }
            i = end == std::string_view::npos ? text.size() : end + 1;
        }
        else if (c == kZeroWidthEnd)
        {
            ++i;
        }
        else if (c == '\n')
        {
            LineBreak();
            ++i;
        }
        else if (static_cast<unsigned char>(c) < 0x20 || c == '\x7f')
        {
            _row.bytes += c; // a bell, say: written, takes no cell
            ++i;
        }
        else
        {
            const Utf8Char decoded = DecodeUtf8(text.substr(i));
            Place(text.substr(i, decoded.length), static_cast<std::size_t>(CodepointWidth(decoded.codepoint)));
            i += decoded.length;
        }
    }
}

void FrameLayout::AddText(std::string_view text, const Style& style, std::size_t base, bool lineBreaks)
{
    const std::string sgr = Sgr(style, _depth);
    if (!sgr.empty())
    {
        _row.bytes += sgr;
        _textStyle = sgr;
    }

    const bool track = base != kUntracked;
    std::size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '\n' && lineBreaks)
        {
            if (track)
            {
                _pending.push_back({ false, base + i });
            }
            LineBreak();
            ++i;
            continue;
        }
        if (track)
        {
            _pending.push_back({ false, base + i });
        }
        const std::size_t next = text[i] == '\n' ? i + 1 : NextCluster(text, i);
        for (std::size_t j = i; j < next;)
        {
            const Utf8Char decoded = DecodeUtf8(text.substr(j));
            const char32_t cp = decoded.codepoint;
            if (cp < 0x20 || cp == 0x7F)
            {
                const char caret[] = { '^', static_cast<char>(cp ^ 0x40) };
                Place(std::string_view(caret, 2), 2);
            }
            else if (cp >= 0x80 && cp < 0xA0)
            {
                static constexpr char kHex[] = "0123456789abcdef";
                const char escaped[] = { '\\', 'u', '0', '0', kHex[(cp >> 4) & 0xF], kHex[cp & 0xF] };
                Place(std::string_view(escaped, 6), 6);
            }
            else
            {
                Place(text.substr(j, decoded.length), static_cast<std::size_t>(CodepointWidth(cp)));
            }
            j += decoded.length;
        }
        i = next;
    }
    if (track)
    {
        _pending.push_back({ false, base + text.size() });
    }

    if (!sgr.empty())
    {
        _row.bytes += kSgrReset;
        _row.bytes += _rawStyle;
        _textStyle.clear();
    }
}

void FrameLayout::LineBreak()
{
    Resolve(Here());
    NewRow(true);
}

void FrameLayout::MarkCursor()
{
    _pending.push_back({ true, 0 });
}

Frame FrameLayout::Finish()
{
    const ScreenCell end = Here();
    Resolve(end);
    if (!_cursorSet)
    {
        _frame.cursor = end;
    }
    _frame.rows.push_back(std::move(_row));
    _row = FrameRow{};
    std::stable_sort(_frame.positions.begin(), _frame.positions.end(),
                     [](const Frame::Position& a, const Frame::Position& b) { return a.offset < b.offset; });
    return std::move(_frame);
}

void FrameLayout::Place(std::string_view bytes, std::size_t width)
{
    Wrap(width);
    if (width > 0)
    {
        Resolve(Here());
    }
    _row.bytes += bytes;
    _row.width += width;
}

void FrameLayout::Wrap(std::size_t width)
{
    if (width == 0 || _row.width + width <= _columns)
    {
        return;
    }
    if (_row.width < _columns)
    {
        // A wide character does not fit in the last cell: fill it, so every terminal wraps here.
        if (!_textStyle.empty())
        {
            _row.bytes += kSgrReset;
        }
        _row.bytes.append(_columns - _row.width, ' ');
        if (!_textStyle.empty())
        {
            _row.bytes += _rawStyle;
            _row.bytes += _textStyle;
        }
        _row.width = _columns;
    }
    NewRow(false);
}

void FrameLayout::NewRow(bool hard)
{
    _row.hardBreak = hard;
    _frame.rows.push_back(std::move(_row));
    _row = FrameRow{};
    _row.prefix = _rawStyle + _textStyle;
}

void FrameLayout::Resolve(ScreenCell cell)
{
    for (const Pending& pending : _pending)
    {
        if (pending.cursor)
        {
            _frame.cursor = cell;
            _cursorSet = true;
        }
        else
        {
            _frame.positions.push_back({ pending.offset, cell });
        }
    }
    _pending.clear();
}

ScreenCell FrameLayout::Here() const noexcept
{
    // A full row means the terminal is about to wrap: the next character, and the cursor, go on the next row.
    if (_row.width >= _columns)
    {
        return { _frame.rows.size() + 1, 0 };
    }
    return { _frame.rows.size(), _row.width };
}

void FrameLayout::TrackRawEscape(std::string_view sequence)
{
    if (!IsSgr(sequence))
    {
        return;
    }
    if (sequence == "\x1b[m" || sequence == "\x1b[0m")
    {
        _rawStyle.clear();
    }
    else
    {
        _rawStyle += sequence;
    }
}

// ---------- Renderer

Renderer::Renderer(Terminal& terminal, ColorDepth depth) : _terminal(terminal), _depth(depth)
{
}

Renderer::~Renderer() = default;

void Renderer::SetSensitive(bool sensitive) noexcept
{
    _sensitive = sensitive;
}

void Renderer::Begin(TerminalSize size, std::string_view prefix, bool markPartialLine)
{
    _columns = std::max<std::size_t>(size.columns, kMinColumns);
    std::string bytes;
    if (markPartialLine)
    {
        // zsh's PROMPT_SP. At the start of a line, the mark and the spaces fill it exactly and `\r` returns to its
        // start, where the mark is erased. After a partial line, they wrap and the mark stays behind it.
        bytes += _depth == ColorDepth::None ? "%" : "\x1b[7m%\x1b[0m";
        bytes.append(_columns - 1, ' ');
        bytes += "\r\x1b[K";
    }
    bytes += PrefixBytes(prefix);
    Send(bytes);
    _drawn = false;
    _cursorRow = 0;
    _endRow = 0;
    _endWidth = 0;
    _drawnRows.clear();
}

void Renderer::Draw(const Frame& frame, TerminalSize size, bool viewport)
{
    _columns = std::max<std::size_t>(size.columns, kMinColumns);
    const std::vector<FrameRow>& rows = frame.rows;
    const bool ownRow = frame.cursor.row >= rows.size();
    const std::size_t total = rows.size() + (ownRow ? 1 : 0);
    const std::size_t height = std::max<std::size_t>(size.rows, 1);
    const std::size_t cursorRow = std::min(frame.cursor.row, total - 1);

    std::size_t first = 0;
    std::size_t last = total;
    if (viewport && total > height)
    {
        first = cursorRow + 1 > height ? cursorRow + 1 - height : 0;
        first = std::min(first, total - height);
        last = first + height;
    }

    std::string bytes = "\x1b[?25l";
    if (_drawn && _cursorRow > 0)
    {
        bytes += Csi(_cursorRow, 'A');
    }
    bytes += "\r\x1b[J";

    const std::size_t lastRow = std::min(last, rows.size());
    if (first < lastRow)
    {
        bytes += rows[first].prefix;
    }
    for (std::size_t r = first; r < lastRow; ++r)
    {
        if (r > first && rows[r - 1].hardBreak)
        {
            bytes += "\r\n";
        }
        bytes += rows[r].bytes;
    }
    std::size_t endRow = lastRow > first ? lastRow - 1 - first : 0;
    std::size_t endWidth = lastRow > first ? rows[lastRow - 1].width : 0;
    if (ownRow && frame.cursor.row < last)
    {
        // The cursor goes just past an exactly full row: write a space to make the terminal wrap, then go back.
        bytes += " \r";
        ++endRow;
        endWidth = 0;
    }
    if (_depth != ColorDepth::None)
    {
        bytes += kSgrReset;
    }

    const std::size_t windowCursorRow = cursorRow - first;
    bytes += '\r';
    if (endRow > windowCursorRow)
    {
        bytes += Csi(endRow - windowCursorRow, 'A');
    }
    if (frame.cursor.column > 0)
    {
        bytes += Csi(frame.cursor.column + 1, 'G');
    }
    bytes += "\x1b[?25h";
    Send(bytes);

    _drawn = true;
    _cursorRow = windowCursorRow;
    _endRow = endRow;
    _endWidth = endWidth;
    _drawnRows.clear();
    for (std::size_t r = first; r < lastRow; ++r)
    {
        FrameRow row;
        row.width = rows[r].width;
        row.hardBreak = rows[r].hardBreak;
        _drawnRows.push_back(std::move(row));
    }
    _drawnCursor = { windowCursorRow, frame.cursor.column };
}

void Renderer::Resized(TerminalSize size) noexcept
{
    const std::size_t columns = std::max<std::size_t>(size.columns, kMinColumns);
    const std::size_t height = std::max<std::size_t>(size.rows, 1);
    _columns = columns;
    if (!_drawn)
    {
        return;
    }
    // Where the cursor's row went, if the terminal re-wrapped every line at the new width.
    std::size_t row = 0;
    std::size_t lineCells = 0;
    for (std::size_t i = 0; i < _drawnRows.size() && i < _drawnCursor.row; ++i)
    {
        lineCells += _drawnRows[i].width;
        if (_drawnRows[i].hardBreak)
        {
            row += std::max<std::size_t>(1, (lineCells + columns - 1) / columns);
            lineCells = 0;
        }
    }
    row += (lineCells + _drawnCursor.column) / columns;
    _cursorRow = std::min(row, height - 1);
}

void Renderer::Finish(std::string_view suffix)
{
    std::string bytes;
    if (_drawn)
    {
        if (_endRow > _cursorRow)
        {
            bytes += Csi(_endRow - _cursorRow, 'B');
        }
        bytes += '\r';
        if (_endWidth >= _columns)
        {
            bytes += "\r\n";
        }
        else if (_endWidth > 0)
        {
            bytes += Csi(_endWidth + 1, 'G');
        }
    }
    bytes += suffix;
    if (!_drawn || _endWidth < _columns || !suffix.empty())
    {
        bytes += "\r\n";
    }
    Send(bytes);
    _drawn = false;
    _cursorRow = 0;
    _endRow = 0;
    _endWidth = 0;
    _drawnRows.clear();
}

void Renderer::Erase()
{
    if (!_drawn)
    {
        return;
    }
    std::string bytes;
    if (_cursorRow > 0)
    {
        bytes += Csi(_cursorRow, 'A');
    }
    bytes += "\r\x1b[J";
    Send(bytes);
    _drawn = false;
    _cursorRow = 0;
    _drawnRows.clear();
}

void Renderer::ClearScreen(std::string_view prefix)
{
    std::string bytes = "\x1b[H\x1b[2J";
    bytes += PrefixBytes(prefix);
    Send(bytes);
    _drawn = false;
    _cursorRow = 0;
    _drawnRows.clear();
}

void Renderer::WriteBelow(std::string_view lines)
{
    Finish();
    std::string bytes = PrefixBytes(lines);
    Send(bytes);
}

void Renderer::Send(std::string& bytes)
{
    _terminal.Write(bytes);
    if (_sensitive)
    {
        WipeString(bytes);
    }
}

std::string PrefixBytes(std::string_view prefix)
{
    std::string bytes;
    bytes.reserve(prefix.size() + 8);
    for (const char c : prefix)
    {
        if (c == '\n')
        {
            bytes += "\r\n";
        }
        else if (c != kZeroWidthStart && c != kZeroWidthEnd)
        {
            bytes += c;
        }
    }
    return bytes;
}

} // namespace pash::console::detail
