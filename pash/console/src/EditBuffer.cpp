#include "EditBuffer.h"

#include "pash/console/Text.h"

#include <algorithm>

namespace pash::console::detail
{

namespace
{

constexpr std::size_t kMaxUndo = 200;

bool IsSpace(char32_t codepoint) noexcept
{
    return codepoint == ' ' || codepoint == '\t' || codepoint == '\n' || codepoint == 0xA0 || codepoint == 0x3000 ||
           (codepoint >= 0x2000 && codepoint <= 0x200A);
}

// Letters and digits, as in readline. Every non-ASCII character that is not a space counts as a letter.
bool IsWordCodepoint(char32_t codepoint) noexcept
{
    if (codepoint < 0x80)
    {
        return (codepoint >= '0' && codepoint <= '9') || (codepoint >= 'a' && codepoint <= 'z') ||
               (codepoint >= 'A' && codepoint <= 'Z');
    }
    return !IsSpace(codepoint);
}

char32_t CodepointAt(std::string_view text, std::size_t offset) noexcept
{
    return DecodeUtf8(text.substr(offset)).codepoint;
}

// Replace `count` bytes at `start`, leaving no copy of the old text in released or unused memory.
void ReplaceWiped(WipedString& text, std::size_t start, std::size_t count, std::string_view with)
{
    WipedString result;
    result.reserve(text.size() - count + with.size());
    result.append(text, 0, start);
    result.append(with);
    result.append(text, start + count);
    text.swap(result);
    WipeString(result);
}

} // namespace

EditBuffer::~EditBuffer()
{
    WipeString(_text);
    WipeString(_kill);
    for (Snapshot& snapshot : _undo)
    {
        WipeString(snapshot.text);
    }
}

void EditBuffer::SetUndo(bool enabled) noexcept
{
    _undoEnabled = enabled;
    if (!enabled)
    {
        for (Snapshot& snapshot : _undo)
        {
            WipeString(snapshot.text);
        }
        _undo.clear();
    }
}

void EditBuffer::Reset(std::string_view text)
{
    ReplaceWiped(_text, 0, _text.size(), text);
    _cursor = _text.size();
    for (Snapshot& snapshot : _undo)
    {
        WipeString(snapshot.text);
    }
    _undo.clear();
    _run = Run::None;
}

void EditBuffer::Assign(std::string_view text, std::size_t cursor)
{
    Save(Run::None);
    ReplaceWiped(_text, 0, _text.size(), text);
    SetCursor(cursor);
    _run = Run::None;
}

void EditBuffer::SetCursor(std::size_t offset) noexcept
{
    offset = std::min(offset, _text.size());
    std::size_t position = LineStart(offset);
    while (position < offset)
    {
        const std::size_t next = NextCluster(_text, position);
        if (next > offset)
        {
            break;
        }
        position = next;
    }
    _cursor = position;
}

void EditBuffer::EndRun() noexcept
{
    _run = Run::None;
}

bool EditBuffer::Insert(std::string_view text)
{
    if (text.empty())
    {
        return false;
    }
    Save(Run::Insert);
    ReplaceWiped(_text, _cursor, 0, text);
    _cursor += text.size();
    _run = Run::Insert;
    return true;
}

bool EditBuffer::Replace(std::size_t start, std::size_t end, std::string_view text)
{
    start = std::min(start, _text.size());
    end = std::clamp(end, start, _text.size());
    if (end == start && text.empty())
    {
        return false;
    }
    Save(Run::None);
    ReplaceWiped(_text, start, end - start, text);
    _cursor = start + text.size();
    _run = Run::None;
    return true;
}

bool EditBuffer::DeleteBackward()
{
    if (_cursor == 0)
    {
        return false;
    }
    const std::size_t start = PrevCluster(_text, _cursor);
    Save(Run::None);
    Erase(start, _cursor);
    _cursor = start;
    _run = Run::None;
    return true;
}

bool EditBuffer::DeleteForward()
{
    if (_cursor >= _text.size())
    {
        return false;
    }
    const std::size_t end = NextCluster(_text, _cursor);
    Save(Run::None);
    Erase(_cursor, end);
    _run = Run::None;
    return true;
}

bool EditBuffer::KillToLineEnd()
{
    std::size_t end = LineEnd(_cursor);
    if (end == _cursor && end < _text.size())
    {
        end = _cursor + 1; // at the end of a line: kill the line break, joining the next line
    }
    return Kill(_cursor, end, false);
}

bool EditBuffer::KillToLineStart()
{
    std::size_t start = LineStart(_cursor);
    if (start == _cursor && start > 0)
    {
        start = _cursor - 1;
    }
    return Kill(start, _cursor, true);
}

bool EditBuffer::KillWordBackward(bool whitespaceDelimited)
{
    if (!whitespaceDelimited)
    {
        return Kill(WordLeft(_cursor), _cursor, true);
    }
    std::size_t position = _cursor;
    while (position > 0 && IsSpace(CodepointAt(_text, PrevCluster(_text, position))))
    {
        position = PrevCluster(_text, position);
    }
    while (position > 0 && !IsSpace(CodepointAt(_text, PrevCluster(_text, position))))
    {
        position = PrevCluster(_text, position);
    }
    return Kill(position, _cursor, true);
}

bool EditBuffer::KillWordForward()
{
    return Kill(_cursor, WordRight(_cursor), false);
}

bool EditBuffer::Yank()
{
    if (_kill.empty())
    {
        return false;
    }
    Save(Run::None);
    ReplaceWiped(_text, _cursor, 0, _kill);
    _cursor += _kill.size();
    _run = Run::None;
    return true;
}

bool EditBuffer::Transpose()
{
    if (_cursor == 0 || _text.empty())
    {
        return false;
    }
    std::size_t first = 0;
    std::size_t middle = 0;
    std::size_t last = 0;
    if (_cursor == LineEnd(_cursor))
    {
        // At the end of a line: swap the two characters before the cursor.
        middle = PrevCluster(_text, _cursor);
        first = PrevCluster(_text, middle);
        last = _cursor;
    }
    else
    {
        first = PrevCluster(_text, _cursor);
        middle = _cursor;
        last = NextCluster(_text, _cursor);
    }
    if (first == middle || middle == last || _text.substr(first, middle - first) == "\n" ||
        _text.substr(middle, last - middle) == "\n")
    {
        return false;
    }
    WipedString swapped;
    swapped.reserve(last - first);
    swapped.append(_text, middle, last - middle);
    swapped.append(_text, first, middle - first);
    Save(Run::None);
    ReplaceWiped(_text, first, last - first, swapped);
    WipeString(swapped);
    _cursor = last;
    _run = Run::None;
    return true;
}

bool EditBuffer::Undo()
{
    if (_undo.empty())
    {
        return false;
    }
    Snapshot& snapshot = _undo.back();
    ReplaceWiped(_text, 0, _text.size(), snapshot.text);
    _cursor = std::min(snapshot.cursor, _text.size());
    WipeString(snapshot.text);
    _undo.pop_back();
    _run = Run::None;
    return true;
}

bool EditBuffer::MoveLeft() noexcept
{
    if (_cursor == 0)
    {
        return false;
    }
    _cursor = PrevCluster(_text, _cursor);
    return true;
}

bool EditBuffer::MoveRight() noexcept
{
    if (_cursor >= _text.size())
    {
        return false;
    }
    _cursor = NextCluster(_text, _cursor);
    return true;
}

bool EditBuffer::MoveWordLeft() noexcept
{
    const std::size_t target = WordLeft(_cursor);
    const bool moved = target != _cursor;
    _cursor = target;
    return moved;
}

bool EditBuffer::MoveWordRight() noexcept
{
    const std::size_t target = WordRight(_cursor);
    const bool moved = target != _cursor;
    _cursor = target;
    return moved;
}

bool EditBuffer::MoveLineStart() noexcept
{
    const std::size_t target = LineStart(_cursor);
    const bool moved = target != _cursor;
    _cursor = target;
    return moved;
}

bool EditBuffer::MoveLineEnd() noexcept
{
    const std::size_t target = LineEnd(_cursor);
    const bool moved = target != _cursor;
    _cursor = target;
    return moved;
}

bool EditBuffer::MoveStart() noexcept
{
    const bool moved = _cursor != 0;
    _cursor = 0;
    return moved;
}

bool EditBuffer::MoveEnd() noexcept
{
    const bool moved = _cursor != _text.size();
    _cursor = _text.size();
    return moved;
}

std::size_t EditBuffer::LineStart(std::size_t offset) const noexcept
{
    if (offset == 0)
    {
        return 0;
    }
    const std::size_t newline = std::string_view(_text).rfind('\n', offset - 1);
    return newline == std::string_view::npos ? 0 : newline + 1;
}

std::size_t EditBuffer::LineEnd(std::size_t offset) const noexcept
{
    const std::size_t newline = std::string_view(_text).find('\n', offset);
    return newline == std::string_view::npos ? _text.size() : newline;
}

std::size_t EditBuffer::WordLeft(std::size_t offset) const noexcept
{
    const std::string_view text = _text;
    std::size_t position = offset;
    while (position > 0 && !IsWordCodepoint(CodepointAt(text, PrevCluster(text, position))))
    {
        position = PrevCluster(text, position);
    }
    while (position > 0 && IsWordCodepoint(CodepointAt(text, PrevCluster(text, position))))
    {
        position = PrevCluster(text, position);
    }
    return position;
}

std::size_t EditBuffer::WordRight(std::size_t offset) const noexcept
{
    const std::string_view text = _text;
    std::size_t position = offset;
    while (position < text.size() && !IsWordCodepoint(CodepointAt(text, position)))
    {
        position = NextCluster(text, position);
    }
    while (position < text.size() && IsWordCodepoint(CodepointAt(text, position)))
    {
        position = NextCluster(text, position);
    }
    return position;
}

void EditBuffer::Save(Run run)
{
    if (!_undoEnabled || (run == Run::Insert && _run == Run::Insert))
    {
        return; // typing continues one undo step
    }
    if (_undo.size() >= kMaxUndo)
    {
        WipeString(_undo.front().text);
        _undo.erase(_undo.begin());
    }
    _undo.push_back(Snapshot{ WipedString(_text), _cursor });
}

bool EditBuffer::Kill(std::size_t start, std::size_t end, bool backward)
{
    if (start >= end)
    {
        return false;
    }
    const bool continuing = _run == Run::KillForward || _run == Run::KillBackward;
    const std::string_view killed = std::string_view(_text).substr(start, end - start);
    if (!continuing)
    {
        ReplaceWiped(_kill, 0, _kill.size(), killed);
    }
    else if (backward)
    {
        ReplaceWiped(_kill, 0, 0, killed);
    }
    else
    {
        ReplaceWiped(_kill, _kill.size(), 0, killed);
    }
    Save(backward ? Run::KillBackward : Run::KillForward);
    Erase(start, end);
    _cursor = start;
    _run = backward ? Run::KillBackward : Run::KillForward;
    return true;
}

void EditBuffer::Erase(std::size_t start, std::size_t end)
{
    ReplaceWiped(_text, start, end - start, {});
}

} // namespace pash::console::detail
