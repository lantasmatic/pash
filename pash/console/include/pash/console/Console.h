/**
 * @file Console.h
 * @brief The console object handed to every command.
 */

#pragma once

/**
 * @defgroup console_api Terminal input and output
 * @brief Use Console for streams, LineEditor for commands and SecretSink for password input.
 * @see pash::console
 */

#include "pash/console/Export.h"
#include "pash/console/Style.h"
#include "pash/console/Terminal.h"

#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>

namespace pash::console
{

namespace detail
{
struct ConsoleAccess;
} // namespace detail

/**
 * @brief How a Console's streams are connected.
 * @ingroup console_api
 */
struct ConsoleOptions
{
    bool interactive = false;   ///< A user is at a terminal: stdin and stdout are both terminals.
    bool outIsTerminal = false; ///< stdout is a terminal.
    bool errIsTerminal = false; ///< stderr is a terminal: spinners and progress bars are drawn.
    bool unicode = true;        ///< Non-ASCII glyphs (box drawing, spinners) can be shown.

    /// Resolve colors from this policy and the environment (TERM, COLORTERM, NO_COLOR). Without one, nothing is
    /// colored until SetColorPolicy() or SetColors() is called.
    std::optional<ColorPolicy> colorPolicy;
};

/**
 * @brief Opens the controlling terminal when it is first needed. May return nullptr.
 */
using TerminalOpener = std::function<std::unique_ptr<Terminal>()>;

/**
 * @brief Everything a command uses to talk to the user.
 * @details
 * - Data goes to Out(); prompts, notices, warnings and errors go to Err() (ARCHITECTURE.md §4.5).
 * - Prompts, the line editor and status widgets use the controlling terminal, GetTerminal(), opened on first use
 *   so that commands which never prompt never touch it.
 * - Each stream has its own color depth, stored in the stream (see Style.h), so `Out() << Styled{…}` is plain text
 *   when stdout is a pipe.
 *
 * The shell creates one Console and passes it down through sdk::Context; there are no global console objects, so
 * tests can build a Console over string streams and a fake terminal.
 * @ingroup console_api
 */
class PASH_CONSOLE_API Console
{
public:
    /**
     * @brief Create a console over the given streams.
     * @param out Stream for data.
     * @param err Stream for diagnostics.
     * @param options How the streams are connected.
     * @param openTerminal Opens the controlling terminal; without one, there is no terminal.
     * @warning The streams must outlive the console.
     */
    Console(std::ostream& out, std::ostream& err, ConsoleOptions options = {}, TerminalOpener openTerminal = {});

    /**
     * @brief Create a console over the process's standard streams and controlling terminal, with colors chosen
     * automatically.
     */
    static Console Standard();

    ~Console();

    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;

    /**
     * @brief Choose colors for both streams and the terminal from a policy and the environment.
     */
    void SetColorPolicy(ColorPolicy policy);

    /**
     * @brief Choose colors explicitly, for example in tests.
     */
    void SetColors(ColorDepth out, ColorDepth err, ColorDepth terminal);

    /// @brief Borrow the data stream. Keep prompts and diagnostics out of piped results.
    std::ostream& Out() const noexcept;

    /// @brief Borrow the diagnostics stream for notices, warnings and errors.
    std::ostream& Err() const noexcept;

    /**
     * @brief Whether a user is at a terminal (stdin and stdout are both terminals).
     */
    bool IsInteractive() const noexcept;

    /// @brief Whether the data stream goes to a terminal. Independent of input and diagnostic streams.
    bool OutIsTerminal() const noexcept;

    /**
     * @brief Whether stderr is a terminal. Spinners and progress bars are drawn only then.
     */
    bool ErrIsTerminal() const noexcept;

    /**
     * @brief The controlling terminal, opened on the first call.
     * @return A borrowed pointer valid until console destruction, or nullptr without a controlling terminal.
     */
    Terminal* GetTerminal();

    /**
     * @brief How many colors prompts and the line editor may use on the terminal.
     */
    ColorDepth TerminalColor() const noexcept;

    /**
     * @brief Whether non-ASCII glyphs can be shown.
     */
    bool Unicode() const noexcept;

    /**
     * @brief Flush Out() and Err(), so that their buffered text appears before anything written to the terminal.
     */
    void Flush();

private:
    friend struct detail::ConsoleAccess;

    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace pash::console
