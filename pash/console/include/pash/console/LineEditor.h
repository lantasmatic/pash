/**
 * @file LineEditor.h
 * @brief A bash-like line editor, and a multi-line text area built on it.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/History.h"
#include "pash/console/Style.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console
{

class SecretSink;
class Terminal;

/**
 * @brief How a read ended.
 * @ingroup console_api
 */
enum class ReadStatus : std::uint8_t
{
    Line,        ///< Enter (or the finish key of the text area).
    Eof,         ///< Ctrl-D on an empty line, or the input ended.
    Interrupted, ///< Ctrl-C.
    Timeout,     ///< No key within ReadOptions::timeout.
};

/**
 * @brief The result of a read.
 * @ingroup console_api
 */
struct ReadResult
{
    ReadStatus status = ReadStatus::Eof;
    std::string text; ///< What was entered (also the partial text after Interrupted or Timeout).
};

/**
 * @brief One completion candidate.
 */
struct CompletionCandidate
{
    std::string text;    ///< Replaces the completed range.
    std::string display; ///< Shown in the list instead of the text, if not empty.
};

/**
 * @brief What a completer offers for the text around the cursor.
 */
struct Completion
{
    std::size_t start = 0; ///< The range of the line the candidates replace, in bytes.
    std::size_t end = 0;
    std::vector<CompletionCandidate> candidates;
    bool appendSpace = true; ///< Add a space after a unique candidate. False for a group path ending in '/'.
};

/**
 * @brief Computes completions for a line and a cursor offset. Exceptions are swallowed: completion simply offers
 * nothing (ARCHITECTURE.md §9.6).
 */
using Completer = std::function<Completion(std::string_view line, std::size_t cursor)>;

/**
 * @brief Settings of one read.
 */
struct ReadOptions
{
    std::string_view initial;                         ///< Text to start with, to edit an existing value.
    std::optional<std::chrono::milliseconds> timeout; ///< Give up after this long without a key (auto-lock).
    bool useHistory = true;                           ///< ReadLine: browse and record history.
    std::string_view continuation;                    ///< ReadText: prompt of the lines after the first.
    std::optional<std::string_view> hint;             ///< ReadText: the line below the text; "" for none.
    bool transient = false; ///< Erase the prompt and the text when the read ends, rather than leave them on the screen.
};

/**
 * @brief Reads lines from a terminal with bash's editing keys.
 * @details
 * - Emacs keys: Ctrl-A/E/B/F, Alt-B/F and Ctrl/Alt+arrows by word, Ctrl-K/U/W, Alt-D, Alt/Ctrl+Backspace,
 *   Ctrl+Delete, Ctrl-Y (yank), Ctrl-T (transpose), Ctrl-_ (undo), Ctrl-L (clear screen).
 * - History on the arrows and Ctrl-P/N, reverse incremental search on Ctrl-R.
 * - Tab completion as in bash: the common prefix first, then a list on the second Tab.
 * - Ctrl-C ends the read as Interrupted, Ctrl-D on an empty line as Eof; Ctrl-Z suspends where job control exists.
 * - Long lines wrap; wide (CJK, emoji) and combining characters are handled; a prompt may have several lines and
 *   colors (PS1, see Prompt.h).
 * - ReadText() is a multi-line text area: Enter inserts a line break, the arrows move between lines, Ctrl-D
 *   finishes.
 *
 * Without a terminal, or on one that does not understand escape sequences (TERM=dumb), lines are read with
 * std::getline from the fallback stream instead: that is how scripts feed pash.
 * @ingroup console_api
 */
class PASH_CONSOLE_API LineEditor
{
public:
    /**
     * @brief Create an editor borrowing the supplied terminal and streams for its lifetime.
     * @param terminal The terminal to edit on, or nullptr to read from `fallback`.
     * @param fallback Read with std::getline when there is no terminal.
     * @param fallbackPrompt Where the prompt is written when reading from `fallback`; nowhere if null.
     */
    LineEditor(Terminal* terminal, std::istream& fallback, std::ostream* fallbackPrompt = nullptr);
    ~LineEditor();

    LineEditor(const LineEditor&) = delete;
    LineEditor& operator=(const LineEditor&) = delete;

    /**
     * @brief How many colors the editor's own text (search prompt, hints) may use.
     */
    void SetColor(ColorDepth depth) noexcept;

    /**
     * @brief Complete on Tab. ReadText() and the sensitive reads never complete.
     */
    void SetCompleter(Completer completer);

    /// @brief Borrow the editable history for this editor. Keep secrets out of this list.
    History& GetHistory() noexcept;

    /**
     * @brief Read one line.
     * @param prompt Shown before the line: may hold several lines, escape sequences and the zero-width markers of
     * Text.h (see ExpandPrompt()).
     * @param options How the read behaves.
     * @return Check ReadResult::status before using the text. A cancelled read can contain partial input.
     * @see ReadSecret() for hidden password entry.
     */
    ReadResult ReadLine(std::string_view prompt, const ReadOptions& options = {});

    /**
     * @brief Read text of several lines.
     */
    ReadResult ReadText(std::string_view prompt, const ReadOptions& options = {});

    /**
     * @brief Edit a sensitive value in view, into a sink: nothing is recorded in the history, the editor's buffers
     * are wiped, and when the read ends the value on screen is replaced by a mask.
     * @return How the read ended; the sink holds the text only after ReadStatus::Line.
     */
    ReadStatus ReadLine(std::string_view prompt, SecretSink& out, const ReadOptions& options = {});

    /**
     * @brief ReadText() for a sensitive value, as the sink overload of ReadLine().
     */
    ReadStatus ReadText(std::string_view prompt, SecretSink& out, const ReadOptions& options = {});

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace pash::console
