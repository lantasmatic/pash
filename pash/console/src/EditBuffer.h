/**
 * @file EditBuffer.h
 * @brief The text being edited: UTF-8, a cursor on character boundaries, a kill buffer and undo.
 */

#pragma once

#include "Wipe.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace pash::console::detail
{

/**
 * @brief Text with a cursor and the editing operations of the line editor.
 * @details
 * - The cursor is a byte offset that always sits on a cluster boundary (Text.h), so a character and its combining
 *   marks move and delete together.
 * - Kills (Ctrl-K, Ctrl-U, Ctrl-W, Alt-D …) go to a single kill buffer; consecutive kills add to it, as in Emacs.
 * - Every change can be undone. Typing a run of characters is undone in one step.
 * - All buffers, including undo snapshots, are wiped when they are released: the text may be sensitive.
 *
 * Every operation returns whether it changed anything.
 */
class EditBuffer
{
public:
    EditBuffer() = default;
    ~EditBuffer();

    EditBuffer(const EditBuffer&) = delete;
    EditBuffer& operator=(const EditBuffer&) = delete;

    std::string_view Text() const noexcept
    {
        return _text;
    }

    std::size_t Cursor() const noexcept
    {
        return _cursor;
    }

    bool Empty() const noexcept
    {
        return _text.empty();
    }

    std::string_view KillBuffer() const noexcept
    {
        return _kill;
    }

    /**
     * @brief Turn undo off (for sensitive values) or on. Turning it off drops the history.
     */
    void SetUndo(bool enabled) noexcept;

    /**
     * @brief Replace the text, with the cursor at the end. Not undoable: starts a fresh edit.
     */
    void Reset(std::string_view text);

    /**
     * @brief Replace the text and place the cursor (clamped to a boundary). Undoable.
     */
    void Assign(std::string_view text, std::size_t cursor);

    /**
     * @brief Move the cursor (clamped to the text and moved back to a cluster boundary).
     */
    void SetCursor(std::size_t offset) noexcept;

    /**
     * @brief End a run of typing or of kills: the next insertion is a separate undo step, the next kill starts a
     * new kill buffer. Called for every command that is not an insertion or a kill.
     */
    void EndRun() noexcept;

    // ---- changes

    bool Insert(std::string_view text);
    bool Replace(std::size_t start, std::size_t end, std::string_view text);
    bool DeleteBackward();
    bool DeleteForward();
    bool KillToLineEnd(); ///< At the end of a line, joins the next one.
    bool KillToLineStart();
    bool KillWordBackward(bool whitespaceDelimited); ///< Ctrl-W stops at whitespace; Alt-Backspace at punctuation.
    bool KillWordForward();
    bool Yank();
    bool Transpose();
    bool Undo();

    // ---- movement

    bool MoveLeft() noexcept;
    bool MoveRight() noexcept;
    bool MoveWordLeft() noexcept;
    bool MoveWordRight() noexcept;
    bool MoveLineStart() noexcept;
    bool MoveLineEnd() noexcept;
    bool MoveStart() noexcept;
    bool MoveEnd() noexcept;

    // ---- queries

    std::size_t LineStart(std::size_t offset) const noexcept;
    std::size_t LineEnd(std::size_t offset) const noexcept;
    std::size_t WordLeft(std::size_t offset) const noexcept;
    std::size_t WordRight(std::size_t offset) const noexcept;

private:
    enum class Run
    {
        None,
        Insert,
        KillForward,
        KillBackward,
    };

    struct Snapshot
    {
        WipedString text;
        std::size_t cursor = 0;
    };

    void Save(Run run);
    bool Kill(std::size_t start, std::size_t end, bool backward);
    void Erase(std::size_t start, std::size_t end);

    WipedString _text;
    std::size_t _cursor = 0;
    WipedString _kill;
    std::vector<Snapshot> _undo;
    Run _run = Run::None;
    bool _undoEnabled = true;
};

} // namespace pash::console::detail
