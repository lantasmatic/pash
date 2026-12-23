/**
 * @file Terminal.h
 * @brief Platform layer of the console library: the controlling terminal.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/Key.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace pash::console
{

class SecretSink;

/**
 * @brief The three standard streams.
 */
enum class Stream
{
    In,
    Out,
    Err,
};

/**
 * @brief Check whether a standard stream is attached to a terminal.
 * @param stream The stream to check.
 * @return True if the stream is a terminal, false if it is a file, pipe or nothing at all.
 */
PASH_CONSOLE_API bool IsTty(Stream stream) noexcept;

/**
 * @brief Prepare the process's terminal for pash.
 * @details On Windows this switches the console to UTF-8 and enables virtual terminal (ANSI escape) processing. On
 * POSIX systems there is nothing to do. Call it once at startup, before writing any output.
 */
PASH_CONSOLE_API void InitializeTerminal() noexcept;

/**
 * @brief The size of a terminal window in character cells.
 */
struct TerminalSize
{
    std::uint16_t columns = 80;
    std::uint16_t rows = 24;

    friend bool operator==(const TerminalSize&, const TerminalSize&) = default;
};

/**
 * @brief What raw mode is for.
 */
enum class RawKind : std::uint8_t
{
    Editor, ///< Line editing: typeahead is kept.
    Secret, ///< A hidden prompt: typeahead is discarded first, as getpass does.
};

/**
 * @brief The controlling terminal: keys in, UTF-8 and escape sequences out.
 * @details Prompts and the line editor use it instead of stdin and stdout, so they work while stdin is a pipe and
 * never mix with the data on stdout (ARCHITECTURE.md §4.5). Implemented for POSIX (/dev/tty) and Windows
 * (CONIN$ and CONOUT$), and by a fake in the tests.
 * @ingroup console_api
 */
class PASH_CONSOLE_API Terminal
{
public:
    virtual ~Terminal();

    /**
     * @brief Wait for the next key, in raw mode.
     * @param timeout How long to wait; forever if empty.
     * @return The key, or nothing when the timeout passed. Key::Resize and Key::Resume report window changes and
     * continuing after a stop; Key::Closed reports that the input ended, and is returned again on every later call.
     */
    virtual std::optional<KeyEvent> ReadKey(std::optional<std::chrono::milliseconds> timeout) = 0;

    /**
     * @brief Write UTF-8 text and escape sequences. Safe to call from several threads.
     */
    virtual void Write(std::string_view bytes) = 0;

    /**
     * @brief The window size. Falls back to COLUMNS and LINES, then to 80x24.
     */
    virtual TerminalSize Size() = 0;

    /**
     * @brief Switch to raw mode: no echo, no line buffering, keys as they are typed, bracketed paste on. Nests.
     * @throws Error If the terminal cannot be switched.
     */
    virtual void EnterRawMode(RawKind kind) = 0;

    /**
     * @brief Undo one EnterRawMode(); the outermost restores the original settings.
     */
    virtual void LeaveRawMode() noexcept = 0;

    /**
     * @brief Read one line with the terminal's own line editing, for terminals without escape sequences.
     * @param echo False for secrets: the typed text is not shown.
     * @param into Receives the line, without its line break.
     * @return False if the input ended before a line break and nothing was read.
     */
    virtual bool ReadCookedLine(bool echo, SecretSink& into) = 0;

    /**
     * @brief Whether the terminal understands escape sequences (cursor movement, colors). False for TERM=dumb.
     */
    virtual bool SupportsVt() const noexcept = 0;

    /**
     * @brief Whether Suspend() can stop the process (job control). False on Windows.
     */
    virtual bool CanSuspend() const noexcept = 0;

    /**
     * @brief Stop the process as Ctrl-Z would in a shell, with the terminal restored, and return after it is
     * continued, back in raw mode.
     */
    virtual void Suspend() = 0;

    /**
     * @brief Hide or show the cursor. While it is hidden, a fatal signal or exit shows it again.
     */
    virtual void SetCursorVisible(bool visible) = 0;
};

/**
 * @brief Raw mode for the lifetime of a scope.
 */
class PASH_CONSOLE_API RawMode
{
public:
    explicit RawMode(Terminal& terminal, RawKind kind = RawKind::Editor);
    ~RawMode();

    RawMode(const RawMode&) = delete;
    RawMode& operator=(const RawMode&) = delete;

private:
    Terminal& _terminal;
};

/**
 * @brief Open the controlling terminal.
 * @return The terminal, or nullptr if the process has none (a daemon, a CI job, a pipe-only MSYS terminal on
 * Windows).
 */
PASH_CONSOLE_API std::unique_ptr<Terminal> OpenControllingTerminal();

/**
 * @brief Why OpenControllingTerminal() returns nullptr, if there is a useful explanation; empty otherwise.
 */
PASH_CONSOLE_API std::string_view TerminalUnavailableReason() noexcept;

/**
 * @brief Put the terminal back the way it was: original mode, cursor visible, bracketed paste off.
 * @details Async-signal-safe on POSIX. pash restores the terminal itself on exit and on fatal signals whose
 * handlers were left at the default; a program that installs its own handlers for SIGINT, SIGTERM and the like
 * calls this from them.
 */
PASH_CONSOLE_API void RestoreTerminal() noexcept;

} // namespace pash::console
