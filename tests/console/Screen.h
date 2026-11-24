/**
 * @file Screen.h
 * @brief A small xterm screen emulator, so tests can check what the console draws rather than the bytes it sends.
 */

#pragma once

#include <pash/console/Text.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console::test
{

/**
 * @brief Interprets the subset of xterm the console uses.
 * @details UTF-8 with cell widths (wide characters take two cells; one that does not fit in the last column wraps,
 * leaving it blank), CR, LF (scrolling at the bottom, into a scrollback), BS, TAB, the pending-wrap state of the
 * last column (cleared by CR and cursor movement), CSI A B C D G H J K, the alternate screen (?1049) and the
 * cursor's visibility (?25). Other sequences, SGR included, are ignored.
 */
class Screen
{
public:
    Screen(int columns, int rows) : _columns(columns), _rows(rows), _cells(Blank(columns, rows))
    {
    }

    void Feed(std::string_view bytes)
    {
        _pending.append(bytes);
        std::size_t i = 0;
        while (i < _pending.size())
        {
            const std::string_view rest = std::string_view(_pending).substr(i);
            const char c = rest[0];
            if (c == '\x1b')
            {
                const std::size_t length = EscapeSequenceLength(rest);
                if (!Complete(rest.substr(0, length)))
                {
                    if (length < rest.size())
                    {
                        i += length; // malformed: skip it
                        continue;
                    }
                    break; // the rest arrives with the next write
                }
                Escape(rest.substr(0, length));
                i += length;
            }
            else if (c == '\r')
            {
                _column = 0;
                _pendingWrap = false;
                ++i;
            }
            else if (c == '\n')
            {
                LineFeed();
                ++i;
            }
            else if (c == '\b')
            {
                _column = std::max(0, _column - 1);
                _pendingWrap = false;
                ++i;
            }
            else if (c == '\t')
            {
                _column = std::min(_columns - 1, (_column / 8 + 1) * 8);
                ++i;
            }
            else if (static_cast<unsigned char>(c) < 0x20 || c == '\x7f')
            {
                ++i; // bell and the like
            }
            else
            {
                const Utf8Char decoded = DecodeUtf8(rest);
                if (decoded.codepoint == kReplacementCharacter && decoded.length == 1 && rest.size() < 4 &&
                    static_cast<unsigned char>(c) >= 0xC0)
                {
                    break; // possibly a character split between two writes
                }
                Put(decoded.codepoint, rest.substr(0, decoded.length));
                i += decoded.length;
            }
        }
        _pending.erase(0, i);
    }

    /// A row's text without trailing blanks.
    std::string Row(int row) const
    {
        std::string text;
        for (const std::string& cell : _cells[static_cast<std::size_t>(row)])
        {
            text += cell;
        }
        while (!text.empty() && text.back() == ' ')
        {
            text.pop_back();
        }
        return text;
    }

    /// Every row, without trailing blank rows.
    std::vector<std::string> Rows() const
    {
        std::vector<std::string> rows;
        for (int r = 0; r < _rows; ++r)
        {
            rows.push_back(Row(r));
        }
        while (!rows.empty() && rows.back().empty())
        {
            rows.pop_back();
        }
        return rows;
    }

    /// The rows joined with "\n".
    std::string Text() const
    {
        std::string text;
        const std::vector<std::string> rows = Rows();
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            text += (i > 0 ? "\n" : "") + rows[i];
        }
        return text;
    }

    int CursorRow() const noexcept
    {
        return _row;
    }

    int CursorColumn() const noexcept
    {
        return _column;
    }

    bool CursorVisible() const noexcept
    {
        return _cursorVisible;
    }

    bool AltScreen() const noexcept
    {
        return _alt;
    }

    /// Lines scrolled off the top of the main screen.
    const std::vector<std::string>& Scrollback() const noexcept
    {
        return _scrollback;
    }

    /// Change the size without re-wrapping, as xterm does.
    void Resize(int columns, int rows)
    {
        for (std::vector<std::string>& row : _cells)
        {
            row.resize(static_cast<std::size_t>(columns), " ");
        }
        _cells.resize(static_cast<std::size_t>(rows), std::vector<std::string>(static_cast<std::size_t>(columns), " "));
        _columns = columns;
        _rows = rows;
        _row = std::min(_row, rows - 1);
        _column = std::min(_column, columns - 1);
    }

private:
    using Grid = std::vector<std::vector<std::string>>;

    static Grid Blank(int columns, int rows)
    {
        return Grid(static_cast<std::size_t>(rows), std::vector<std::string>(static_cast<std::size_t>(columns), " "));
    }

    static bool Complete(std::string_view sequence)
    {
        if (sequence.size() < 2)
        {
            return false;
        }
        const char kind = sequence[1];
        if (kind == '[')
        {
            const auto last = static_cast<unsigned char>(sequence.back());
            return sequence.size() > 2 && last >= 0x40 && last <= 0x7E;
        }
        if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' || kind == '_')
        {
            return sequence.back() == '\x07' ||
                   (sequence.size() >= 2 && sequence.substr(sequence.size() - 2) == "\x1b\\");
        }
        const auto last = static_cast<unsigned char>(sequence.back());
        return last >= 0x30 && last <= 0x7E;
    }

    std::string& At(int row, int column)
    {
        return _cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
    }

    // Writing over half of a wide character blanks the other half.
    void Clobber(int column)
    {
        if (At(_row, column).empty() && column > 0)
        {
            At(_row, column - 1) = " ";
        }
        if (column + 1 < _columns && At(_row, column + 1).empty())
        {
            At(_row, column + 1) = " ";
        }
    }

    void Put(char32_t codepoint, std::string_view bytes)
    {
        const int width = CodepointWidth(codepoint);
        if (width == 0)
        {
            int target = _pendingWrap ? _columns - 1 : _column - 1;
            while (target > 0 && At(_row, target).empty())
            {
                --target;
            }
            if (target >= 0)
            {
                At(_row, target) += bytes;
            }
            return;
        }
        if (_pendingWrap)
        {
            _column = 0;
            LineFeed();
        }
        if (width == 2 && _column == _columns - 1)
        {
            Clobber(_column);
            At(_row, _column) = " ";
            _column = 0;
            LineFeed();
        }
        Clobber(_column);
        At(_row, _column) = std::string(bytes);
        if (width == 2)
        {
            Clobber(_column + 1);
            At(_row, _column + 1).clear();
        }
        _column += width;
        if (_column >= _columns)
        {
            _column = _columns - 1;
            _pendingWrap = true;
        }
    }

    void LineFeed()
    {
        _pendingWrap = false;
        if (_row < _rows - 1)
        {
            ++_row;
            return;
        }
        if (!_alt)
        {
            std::string line;
            for (const std::string& cell : _cells.front())
            {
                line += cell;
            }
            while (!line.empty() && line.back() == ' ')
            {
                line.pop_back();
            }
            _scrollback.push_back(line);
        }
        _cells.erase(_cells.begin());
        _cells.emplace_back(static_cast<std::size_t>(_columns), " ");
    }

    void ClearRow(int row, int from, int to)
    {
        for (int c = std::max(0, from); c < std::min(_columns, to); ++c)
        {
            At(row, c) = " ";
        }
    }

    void Escape(std::string_view sequence)
    {
        if (sequence.size() < 3 || sequence[1] != '[')
        {
            return; // OSC, charset selection, …: ignored
        }
        std::string_view body = sequence.substr(2, sequence.size() - 3);
        const char final = sequence.back();
        const bool privateMode = !body.empty() && body.front() == '?';
        if (privateMode)
        {
            body.remove_prefix(1);
        }
        std::vector<int> numbers;
        std::size_t start = 0;
        while (start <= body.size())
        {
            const std::size_t end = std::min(body.find(';', start), body.size());
            int value = 0;
            for (std::size_t j = start; j < end; ++j)
            {
                value = value * 10 + (body[j] - '0');
            }
            numbers.push_back(value);
            start = end + 1;
        }
        const int first = numbers.empty() ? 0 : numbers[0];
        const int count = std::max(1, first);

        if (privateMode)
        {
            if (first == 1049 && (final == 'h') != _alt)
            {
                if (final == 'h')
                {
                    _saved = _cells;
                    _savedRow = _row;
                    _savedColumn = _column;
                    _cells = Blank(_columns, _rows);
                    _alt = true;
                }
                else
                {
                    _cells = _saved;
                    _row = _savedRow;
                    _column = _savedColumn;
                    _alt = false;
                }
            }
            else if (first == 25)
            {
                _cursorVisible = final == 'h';
            }
            return;
        }

        switch (final)
        {
        case 'A':
            _row = std::max(0, _row - count);
            break;
        case 'B':
            _row = std::min(_rows - 1, _row + count);
            break;
        case 'C':
            _column = std::min(_columns - 1, _column + count);
            break;
        case 'D':
            _column = std::max(0, _column - count);
            break;
        case 'G':
            _column = std::clamp(count - 1, 0, _columns - 1);
            break;
        case 'H':
        case 'f':
            _row = std::clamp(count - 1, 0, _rows - 1);
            _column = std::clamp((numbers.size() > 1 ? std::max(1, numbers[1]) : 1) - 1, 0, _columns - 1);
            break;
        case 'J':
            if (first == 0)
            {
                ClearRow(_row, _column, _columns);
                for (int r = _row + 1; r < _rows; ++r)
                {
                    ClearRow(r, 0, _columns);
                }
            }
            else if (first == 1)
            {
                for (int r = 0; r < _row; ++r)
                {
                    ClearRow(r, 0, _columns);
                }
                ClearRow(_row, 0, _column + 1);
            }
            else if (first == 2)
            {
                _cells = Blank(_columns, _rows);
            }
            else if (first == 3)
            {
                _scrollback.clear();
            }
            break;
        case 'K':
            if (first == 0)
            {
                ClearRow(_row, _column, _columns);
            }
            else if (first == 1)
            {
                ClearRow(_row, 0, _column + 1);
            }
            else
            {
                ClearRow(_row, 0, _columns);
            }
            break;
        default:
            return; // SGR and the rest: no effect on the text
        }
        _pendingWrap = false;
    }

    int _columns;
    int _rows;
    Grid _cells;
    Grid _saved;
    std::vector<std::string> _scrollback;
    std::string _pending;
    int _row = 0;
    int _column = 0;
    int _savedRow = 0;
    int _savedColumn = 0;
    bool _pendingWrap = false;
    bool _alt = false;
    bool _cursorVisible = true;
};

} // namespace pash::console::test
