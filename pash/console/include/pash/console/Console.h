/**
 * @file Console.h
 * @brief The console object handed to every command.
 */

#pragma once

#include "pash/console/Export.h"

#include <iosfwd>

namespace pash::console
{

/**
 * @brief Bundles the output streams a command may use.
 * @details Data goes to Out(); prompts, notices, warnings and errors go to Err() (ARCHITECTURE.md §4.5). The shell
 * creates one Console and passes it down through sdk::Context; there are no global console objects, so tests can
 * build a Console over string streams.
 * @note Styled output, prompts and the line editor arrive in roadmap phase 2 (ARCHITECTURE.md §8).
 */
class PASH_CONSOLE_API Console
{
public:
    /**
     * @brief Create a console over the given streams.
     * @param out Stream for data.
     * @param err Stream for diagnostics.
     * @param interactive Whether a user is at a terminal (stdin and stdout are both terminals).
     * @warning The streams must outlive the console.
     */
    Console(std::ostream& out, std::ostream& err, bool interactive) noexcept;

    /**
     * @brief Create a console over the process's standard output and error streams.
     */
    static Console Standard() noexcept;

    std::ostream& Out() const noexcept;

    std::ostream& Err() const noexcept;

    bool IsInteractive() const noexcept;

private:
    std::ostream* _out;
    std::ostream* _err;
    bool _interactive;
};

} // namespace pash::console
