#include "pash/console/LineEditor.h"

#include "pash/console/Secret.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "EditBuffer.h"
#include "Renderer.h"
#include "Wipe.h"

#include <algorithm>
#include <istream>
#include <ostream>

namespace pash::console
{

namespace
{

constexpr std::string_view kDefaultHint = "Ctrl-D to finish, Ctrl-C to cancel";
constexpr std::size_t kListConfirmThreshold = 100;
constexpr std::string_view kTabSpaces = "    ";

enum class Mode
{
    Line,
    Text,
};

enum class Outcome
{
    Continue,
    Accept,
    Eof,
    Interrupt,
};

std::string CommonPrefix(const std::vector<CompletionCandidate>& candidates)
{
    std::string prefix = candidates.front().text;
    for (const CompletionCandidate& candidate : candidates)
    {
        std::size_t length = 0;
        while (length < prefix.size() && length < candidate.text.size() && prefix[length] == candidate.text[length])
        {
            ++length;
        }
        prefix.resize(length);
    }
    while (!prefix.empty() && !IsValidUtf8(prefix))
    {
        prefix.pop_back(); // do not cut a character in half
    }
    return prefix;
}

// One read: the buffer, the frame on screen, and the state of history browsing, search and completion.
class Session
{
public:
    Session(Terminal& terminal, History* history, const Completer* completer, ColorDepth color, std::string_view prompt,
            const ReadOptions& options, Mode mode, bool sensitive)
        : _terminal(terminal), _history(history), _completer(completer), _color(color), _mode(mode),
          _sensitive(sensitive), _options(options), _renderer(terminal, color)
    {
        const std::size_t newline = prompt.rfind('\n');
        _prefix = newline == std::string_view::npos ? std::string_view{} : prompt.substr(0, newline + 1);
        _promptLine = newline == std::string_view::npos ? prompt : prompt.substr(newline + 1);
        if (mode == Mode::Text)
        {
            _continuation = options.continuation.empty() ? std::string(DisplayWidth(_promptLine), ' ')
                                                         : std::string(options.continuation);
            _hint = options.hint ? std::string(*options.hint) : std::string(kDefaultHint);
        }
        _buffer.Reset(options.initial);
        _renderer.SetSensitive(sensitive);
    }

    ~Session()
    {
        detail::WipeString(_savedLine);
        detail::WipeString(_searchOriginal);
        detail::WipeString(_query);
    }

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    ReadStatus Run()
    {
        const RawMode raw(_terminal, RawKind::Editor);
        _size = _terminal.Size();
        _renderer.Begin(_size, _prefix, true);
        Draw();
        for (;;)
        {
            std::optional<KeyEvent> key = _terminal.ReadKey(_options.timeout);
            if (!key)
            {
                End("");
                return ReadStatus::Timeout;
            }
            const Outcome outcome = Handle(*key);
            detail::WipeString(key->text);
            switch (outcome)
            {
            case Outcome::Continue:
                Draw();
                break;
            case Outcome::Accept:
                End("");
                return ReadStatus::Line;
            case Outcome::Eof:
                End("");
                return ReadStatus::Eof;
            case Outcome::Interrupt:
                End("^C");
                return ReadStatus::Interrupted;
            }
        }
    }

    std::string_view Text() const noexcept
    {
        return _buffer.Text();
    }

private:
    // ---------- drawing

    void Draw(bool viewport = true)
    {
        detail::FrameLayout layout(_size.columns, _color);
        if (_searching)
        {
            const std::string label =
                std::string(_searchFailed ? "(failed reverse-i-search)'" : "(reverse-i-search)'") +
                EscapeControls(_query) + "': ";
            layout.AddRaw(Paint(label, styles::Muted, _color));
        }
        else
        {
            layout.AddRaw(_promptLine);
        }

        const std::string_view text = _buffer.Text();
        if (_masked)
        {
            layout.AddText(Mask(text), {}, detail::FrameLayout::kUntracked);
        }
        else if (_mode == Mode::Line)
        {
            layout.AddText(text, {}, 0);
        }
        else
        {
            std::size_t start = 0;
            for (;;)
            {
                const std::size_t end = text.find('\n', start);
                layout.AddText(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start),
                               {}, start);
                if (end == std::string_view::npos)
                {
                    break;
                }
                layout.LineBreak();
                layout.AddRaw(_continuation);
                start = end + 1;
            }
            if (_showHint && !_hint.empty())
            {
                layout.LineBreak();
                layout.AddText(_hint, styles::Muted, detail::FrameLayout::kUntracked);
            }
        }

        _frame = layout.Finish();
        if (!_masked)
        {
            if (const auto cell = _frame.CellOf(_buffer.Cursor()))
            {
                _frame.cursor = *cell;
            }
        }
        _renderer.Draw(_frame, _size, viewport);
    }

    // Leave the frame on screen, complete (or masked), and move to the next line; or erase it, if transient.
    void End(std::string_view suffix)
    {
        if (_options.transient)
        {
            _renderer.Erase();
            return;
        }
        _searching = false;
        _showHint = false;
        _masked = _sensitive;
        // The whole text goes to the scrollback, not just the window around the cursor; a sensitive value is
        // masked first.
        Draw(_sensitive);
        _renderer.Finish(suffix);
    }

    // ---------- keys

    Outcome Handle(const KeyEvent& key)
    {
        switch (key.key)
        {
        case Key::Resize:
            _size = _terminal.Size();
            _renderer.Resized(_size);
            return Outcome::Continue;
        case Key::Resume:
            _size = _terminal.Size();
            _renderer.Begin(_size, _prefix, true);
            return Outcome::Continue;
        case Key::Closed:
            return Outcome::Eof;
        default:
            break;
        }

        if (_searching)
        {
            if (const auto outcome = HandleSearch(key))
            {
                return *outcome;
            }
        }

        const bool afterTab = _lastWasTab;
        const bool afterEscape = _escapePending;
        _lastWasTab = false;
        _escapePending = false;
        _vertical = false;

        const Outcome outcome = Dispatch(key, afterTab, afterEscape);
        if (!_vertical)
        {
            _goalColumn.reset();
        }
        return outcome;
    }

    Outcome Dispatch(const KeyEvent& key, bool afterTab, bool afterEscape)
    {
        const std::uint8_t mods = key.modifiers;
        const bool word = (mods & (Modifier::Ctrl | Modifier::Alt)) != 0;
        switch (key.key)
        {
        case Key::Enter:
            if (_mode == Mode::Text && mods == Modifier::None && !afterEscape)
            {
                _buffer.Insert("\n");
                return Outcome::Continue;
            }
            return Outcome::Accept;
        case Key::Escape:
            _escapePending = true; // Esc then Enter finishes the text area
            return Outcome::Continue;
        case Key::Tab:
            if (mods == Modifier::None)
            {
                if (_mode == Mode::Text)
                {
                    _buffer.Insert(kTabSpaces);
                }
                else
                {
                    Complete(afterTab);
                }
            }
            return Outcome::Continue;
        case Key::Paste:
            InsertPaste(key.text);
            return Outcome::Continue;
        case Key::Char:
            return DispatchChar(key);
        case Key::Left:
            Move(word ? &detail::EditBuffer::MoveWordLeft : &detail::EditBuffer::MoveLeft);
            return Outcome::Continue;
        case Key::Right:
            Move(word ? &detail::EditBuffer::MoveWordRight : &detail::EditBuffer::MoveRight);
            return Outcome::Continue;
        case Key::Home:
            Move((mods & Modifier::Ctrl) ? &detail::EditBuffer::MoveStart : &detail::EditBuffer::MoveLineStart);
            return Outcome::Continue;
        case Key::End:
            Move((mods & Modifier::Ctrl) ? &detail::EditBuffer::MoveEnd : &detail::EditBuffer::MoveLineEnd);
            return Outcome::Continue;
        case Key::Up:
            Previous();
            return Outcome::Continue;
        case Key::Down:
            Next();
            return Outcome::Continue;
        case Key::PageUp:
        case Key::PageDown:
            if (_mode == Mode::Text)
            {
                const long rows = std::max<long>(1, static_cast<long>(_size.rows) - 2);
                VerticalMove(key.key == Key::PageUp ? -rows : rows);
            }
            return Outcome::Continue;
        case Key::Backspace:
            if (word)
            {
                _buffer.KillWordBackward(false);
            }
            else
            {
                _buffer.DeleteBackward();
            }
            return Outcome::Continue;
        case Key::Delete:
            if (word)
            {
                _buffer.KillWordForward();
            }
            else
            {
                _buffer.DeleteForward();
            }
            return Outcome::Continue;
        default:
            return Outcome::Continue; // Insert, F-keys, Shift+Tab: nothing
        }
    }

    Outcome DispatchChar(const KeyEvent& key)
    {
        const std::uint8_t mods = key.modifiers;
        if (mods == Modifier::None || mods == Modifier::Shift)
        {
            char bytes[4];
            const std::size_t length = EncodeUtf8(key.codepoint, bytes);
            _buffer.Insert(std::string_view(bytes, length));
            detail::Wipe(bytes, sizeof(bytes));
            return Outcome::Continue;
        }

        if (mods == Modifier::Ctrl)
        {
            switch (key.codepoint)
            {
            case 'a':
                Move(&detail::EditBuffer::MoveLineStart);
                break;
            case 'e':
                Move(&detail::EditBuffer::MoveLineEnd);
                break;
            case 'b':
                Move(&detail::EditBuffer::MoveLeft);
                break;
            case 'f':
                Move(&detail::EditBuffer::MoveRight);
                break;
            case 'd':
                if (_mode == Mode::Text)
                {
                    return Outcome::Accept;
                }
                if (_buffer.Empty())
                {
                    return Outcome::Eof;
                }
                _buffer.DeleteForward();
                break;
            case 'k':
                _buffer.KillToLineEnd();
                break;
            case 'u':
                _buffer.KillToLineStart();
                break;
            case 'w':
                _buffer.KillWordBackward(true);
                break;
            case 'y':
                _buffer.Yank();
                break;
            case 't':
                _buffer.Transpose();
                break;
            case 'p':
                Previous();
                break;
            case 'n':
                Next();
                break;
            case 'r':
                StartSearch();
                break;
            case 'l':
                _renderer.ClearScreen(_prefix);
                break;
            case 'c':
                return Outcome::Interrupt;
            case 'z':
                if (_terminal.CanSuspend())
                {
                    Suspend();
                }
                else
                {
                    _buffer.Undo(); // Windows: Ctrl-Z is undo
                }
                break;
            case '_':
            case '/':
                _buffer.Undo();
                break;
            default:
                break;
            }
            return Outcome::Continue;
        }

        if (mods == Modifier::Alt)
        {
            switch (key.codepoint)
            {
            case 'b':
                Move(&detail::EditBuffer::MoveWordLeft);
                break;
            case 'f':
                Move(&detail::EditBuffer::MoveWordRight);
                break;
            case 'd':
                _buffer.KillWordForward();
                break;
            default:
                break;
            }
        }
        return Outcome::Continue;
    }

    void Move(bool (detail::EditBuffer::*move)() noexcept)
    {
        _buffer.EndRun();
        (_buffer.*move)();
    }

    void Previous()
    {
        if (_mode == Mode::Text)
        {
            VerticalMove(-1);
            return;
        }
        _buffer.EndRun();
        if (!_history || _history->Empty())
        {
            return;
        }
        if (!_historyIndex)
        {
            detail::WipeString(_savedLine);
            _savedLine.append(_buffer.Text());
            _historyIndex = _history->Size();
        }
        if (*_historyIndex == 0)
        {
            return;
        }
        --*_historyIndex;
        _buffer.Assign(_history->At(*_historyIndex), std::string_view::npos);
    }

    void Next()
    {
        if (_mode == Mode::Text)
        {
            VerticalMove(1);
            return;
        }
        _buffer.EndRun();
        if (!_historyIndex)
        {
            return;
        }
        if (*_historyIndex + 1 < _history->Size())
        {
            ++*_historyIndex;
            _buffer.Assign(_history->At(*_historyIndex), std::string_view::npos);
        }
        else
        {
            _historyIndex.reset();
            _buffer.Assign(_savedLine, std::string_view::npos);
        }
    }

    // Move by screen rows, keeping the column the movement started in.
    void VerticalMove(long rows)
    {
        _buffer.EndRun();
        _vertical = true;
        const auto cell = _frame.CellOf(_buffer.Cursor());
        if (!cell || _frame.positions.empty())
        {
            return;
        }
        if (!_goalColumn)
        {
            _goalColumn = cell->column;
        }
        std::size_t firstRow = _frame.positions.front().cell.row;
        std::size_t lastRow = firstRow;
        for (const detail::Frame::Position& position : _frame.positions)
        {
            firstRow = std::min(firstRow, position.cell.row);
            lastRow = std::max(lastRow, position.cell.row);
        }
        const long target = static_cast<long>(cell->row) + rows;
        if (target < static_cast<long>(firstRow))
        {
            _buffer.MoveStart();
            return;
        }
        if (target > static_cast<long>(lastRow))
        {
            _buffer.MoveEnd();
            return;
        }
        if (const auto offset = _frame.OffsetAt(static_cast<std::size_t>(target), *_goalColumn))
        {
            _buffer.SetCursor(*offset);
        }
    }

    void InsertPaste(std::string_view text)
    {
        std::string cleaned;
        cleaned.reserve(text.size() * (_mode == Mode::Text ? 4 : 1));
        for (const char c : text)
        {
            if (c == '\n')
            {
                cleaned += _mode == Mode::Text ? '\n' : ' ';
            }
            else if (c == '\t')
            {
                cleaned += _mode == Mode::Text ? kTabSpaces : " ";
            }
            else if (static_cast<unsigned char>(c) >= 0x20 && c != '\x7f')
            {
                cleaned += c;
            }
        }
        _buffer.EndRun();
        _buffer.Insert(cleaned);
        _buffer.EndRun(); // a paste is one undo step
        detail::WipeString(cleaned);
    }

    void Suspend()
    {
        _renderer.Finish();
        _terminal.Suspend();
        _size = _terminal.Size();
        _renderer.Begin(_size, _prefix, true);
    }

    // ---------- reverse incremental search

    void StartSearch()
    {
        if (_mode != Mode::Line || !_history || _history->Empty())
        {
            return;
        }
        _buffer.EndRun();
        _searching = true;
        _searchFailed = false;
        detail::WipeString(_query);
        detail::WipeString(_searchOriginal);
        _searchOriginal.append(_buffer.Text());
        _searchOriginalCursor = _buffer.Cursor();
        _searchIndex = _history->Size();
    }

    // Search lines older than `before` (exclusive) for the query.
    void SearchFrom(std::size_t before)
    {
        for (std::size_t i = std::min(before, _history->Size()); i-- > 0;)
        {
            const std::string& line = _history->At(i);
            const std::size_t found = line.find(_query);
            if (found != std::string::npos)
            {
                _searchIndex = i;
                _searchFailed = false;
                _buffer.Assign(line, found);
                return;
            }
        }
        _searchFailed = true;
    }

    std::optional<Outcome> HandleSearch(const KeyEvent& key)
    {
        if (key.key == Key::Char && (key.modifiers == Modifier::None || key.modifiers == Modifier::Shift))
        {
            AppendUtf8(_query, key.codepoint);
            // The current match may still match the longer query.
            SearchFrom(_searchIndex < _history->Size() ? _searchIndex + 1 : _history->Size());
            return Outcome::Continue;
        }
        if (key.Is(Key::Backspace))
        {
            if (!_query.empty())
            {
                _query.resize(PrevCluster(_query, _query.size()));
            }
            if (_query.empty())
            {
                _searchFailed = false;
                _searchIndex = _history->Size();
                _buffer.Assign(_searchOriginal, _searchOriginalCursor);
            }
            else
            {
                SearchFrom(_history->Size());
            }
            return Outcome::Continue;
        }
        if (key.IsCtrl('r'))
        {
            if (!_query.empty())
            {
                SearchFrom(_searchIndex);
            }
            return Outcome::Continue;
        }
        if (key.IsCtrl('g'))
        {
            _searching = false;
            _buffer.Assign(_searchOriginal, _searchOriginalCursor);
            return Outcome::Continue;
        }
        if (key.IsCtrl('c'))
        {
            _searching = false;
            return Outcome::Interrupt;
        }
        if (key.key == Key::Enter)
        {
            _searching = false;
            return Outcome::Accept;
        }
        _searching = false;
        if (key.key == Key::Escape)
        {
            return Outcome::Continue; // keep the match for editing
        }
        return std::nullopt; // any other key ends the search and then does what it always does
    }

    // ---------- completion

    void Complete(bool afterTab)
    {
        _buffer.EndRun();
        _lastWasTab = true;
        if (!_completer || !*_completer || _sensitive)
        {
            return;
        }
        Completion completion;
        try
        {
            completion = (*_completer)(_buffer.Text(), _buffer.Cursor());
        }
        catch (...)
        {
            return;
        }
        std::vector<CompletionCandidate>& candidates = completion.candidates;
        if (candidates.empty())
        {
            return;
        }
        const std::size_t start = std::min(completion.start, _buffer.Text().size());
        const std::size_t end = std::clamp(completion.end, start, _buffer.Text().size());

        if (candidates.size() == 1)
        {
            _buffer.Replace(start, end, candidates.front().text + (completion.appendSpace ? " " : ""));
            _buffer.EndRun();
            _lastWasTab = false;
            return;
        }
        const std::string prefix = CommonPrefix(candidates);
        if (prefix.size() > end - start && _buffer.Text().substr(start, end - start) != prefix)
        {
            _buffer.Replace(start, end, prefix);
            _buffer.EndRun();
            return;
        }
        if (afterTab)
        {
            List(candidates);
        }
    }

    void List(const std::vector<CompletionCandidate>& candidates)
    {
        _renderer.Finish();
        if (candidates.size() > kListConfirmThreshold)
        {
            _terminal.Write("Display all " + std::to_string(candidates.size()) + " possibilities? (y or n)");
            bool show = false;
            for (;;)
            {
                const std::optional<KeyEvent> answer = _terminal.ReadKey(std::nullopt);
                if (!answer || answer->key == Key::Closed || answer->IsCtrl('c') || answer->Is(Key::Escape))
                {
                    break;
                }
                if (answer->key == Key::Char && answer->modifiers == Modifier::None &&
                    (answer->codepoint == 'y' || answer->codepoint == 'Y' || answer->codepoint == ' '))
                {
                    show = true;
                    break;
                }
                if (answer->key == Key::Char && answer->modifiers == Modifier::None &&
                    (answer->codepoint == 'n' || answer->codepoint == 'N'))
                {
                    break;
                }
            }
            _terminal.Write("\r\n");
            if (!show)
            {
                _renderer.Begin(_size, _prefix, false);
                return;
            }
        }

        std::vector<std::string> items;
        std::size_t widest = 0;
        for (const CompletionCandidate& candidate : candidates)
        {
            items.push_back(EscapeControls(candidate.display.empty() ? candidate.text : candidate.display));
            widest = std::max(widest, DisplayWidth(items.back()));
        }
        const std::size_t cell = widest + 2;
        const std::size_t columns = std::max<std::size_t>(1, (static_cast<std::size_t>(_size.columns) + 2) / cell);
        const std::size_t rows = (items.size() + columns - 1) / columns;
        std::string listing;
        for (std::size_t row = 0; row < rows; ++row)
        {
            for (std::size_t column = 0; column < columns; ++column)
            {
                const std::size_t index = column * rows + row;
                if (index >= items.size())
                {
                    break;
                }
                listing += items[index];
                const std::size_t next = (column + 1) * rows + row;
                if (column + 1 < columns && next < items.size())
                {
                    listing.append(cell - DisplayWidth(items[index]), ' ');
                }
            }
            listing += "\r\n";
        }
        _terminal.Write(listing);
        _renderer.Begin(_size, _prefix, false);
    }

    Terminal& _terminal;
    History* _history;
    const Completer* _completer;
    ColorDepth _color;
    Mode _mode;
    bool _sensitive;
    const ReadOptions& _options;
    std::string_view _prefix;
    std::string_view _promptLine;
    std::string _continuation;
    std::string _hint;
    detail::EditBuffer _buffer;
    detail::Renderer _renderer;
    detail::Frame _frame;
    TerminalSize _size;
    bool _showHint = true;
    bool _masked = false;

    std::optional<std::size_t> _historyIndex;
    std::string _savedLine;

    bool _searching = false;
    bool _searchFailed = false;
    std::string _query;
    std::size_t _searchIndex = 0;
    std::string _searchOriginal;
    std::size_t _searchOriginalCursor = 0;

    bool _lastWasTab = false;
    bool _escapePending = false;
    bool _vertical = false;
    std::optional<std::size_t> _goalColumn;
};

void StripCarriageReturn(std::string& line)
{
    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
}

} // namespace

struct LineEditor::Impl
{
    Impl(Terminal* terminal, std::istream& fallback, std::ostream* fallbackPrompt)
        : terminal(terminal), fallback(&fallback), fallbackPrompt(fallbackPrompt)
    {
    }

    bool UseTerminal() const noexcept
    {
        return terminal && terminal->SupportsVt();
    }

    ReadResult ReadFallback(std::string_view prompt, Mode mode) const
    {
        if (fallbackPrompt)
        {
            *fallbackPrompt << StripEscapes(prompt) << std::flush;
        }
        std::string line;
        if (mode == Mode::Line)
        {
            if (!std::getline(*fallback, line))
            {
                return { ReadStatus::Eof, {} };
            }
            StripCarriageReturn(line);
            return { ReadStatus::Line, std::move(line) };
        }
        std::string text;
        bool any = false;
        while (std::getline(*fallback, line))
        {
            StripCarriageReturn(line);
            if (any)
            {
                text += '\n';
            }
            text += line;
            any = true;
        }
        detail::WipeString(line);
        return { any ? ReadStatus::Line : ReadStatus::Eof, std::move(text) };
    }

    ReadResult Read(std::string_view prompt, const ReadOptions& options, Mode mode)
    {
        if (!UseTerminal())
        {
            return ReadFallback(prompt, mode);
        }
        History* sessionHistory = mode == Mode::Line && options.useHistory ? &history : nullptr;
        Session session(*terminal, sessionHistory, mode == Mode::Line ? &completer : nullptr, color, prompt, options,
                        mode, false);
        const ReadStatus status = session.Run();
        ReadResult result{ status, std::string(session.Text()) };
        if (status == ReadStatus::Line && sessionHistory)
        {
            history.Add(result.text);
        }
        return result;
    }

    ReadStatus ReadSensitive(std::string_view prompt, SecretSink& out, const ReadOptions& options, Mode mode)
    {
        out.Clear();
        if (!UseTerminal())
        {
            ReadResult result = ReadFallback(prompt, mode);
            if (result.status == ReadStatus::Line)
            {
                out.Append(result.text);
            }
            detail::WipeString(result.text);
            return result.status;
        }
        Session session(*terminal, nullptr, nullptr, color, prompt, options, mode, true);
        const ReadStatus status = session.Run();
        if (status == ReadStatus::Line)
        {
            out.Append(session.Text());
        }
        return status;
    }

    Terminal* terminal;
    std::istream* fallback;
    std::ostream* fallbackPrompt;
    History history;
    Completer completer;
    ColorDepth color = ColorDepth::None;
};

LineEditor::LineEditor(Terminal* terminal, std::istream& fallback, std::ostream* fallbackPrompt)
    : _impl(std::make_unique<Impl>(terminal, fallback, fallbackPrompt))
{
}

LineEditor::~LineEditor() = default;

void LineEditor::SetColor(ColorDepth depth) noexcept
{
    _impl->color = depth;
}

void LineEditor::SetCompleter(Completer completer)
{
    _impl->completer = std::move(completer);
}

History& LineEditor::GetHistory() noexcept
{
    return _impl->history;
}

ReadResult LineEditor::ReadLine(std::string_view prompt, const ReadOptions& options)
{
    return _impl->Read(prompt, options, Mode::Line);
}

ReadResult LineEditor::ReadText(std::string_view prompt, const ReadOptions& options)
{
    return _impl->Read(prompt, options, Mode::Text);
}

ReadStatus LineEditor::ReadLine(std::string_view prompt, SecretSink& out, const ReadOptions& options)
{
    return _impl->ReadSensitive(prompt, out, options, Mode::Line);
}

ReadStatus LineEditor::ReadText(std::string_view prompt, SecretSink& out, const ReadOptions& options)
{
    return _impl->ReadSensitive(prompt, out, options, Mode::Text);
}

} // namespace pash::console
