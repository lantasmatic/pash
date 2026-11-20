/**
 * @file Terminal.h
 * @brief Platform layer of the console library.
 * @note Raw mode, key reading, window size and the line editor arrive in roadmap phase 2 (ARCHITECTURE.md §8).
 */

#pragma once

#include "pash/console/Export.h"

namespace pash::console
{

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

} // namespace pash::console
