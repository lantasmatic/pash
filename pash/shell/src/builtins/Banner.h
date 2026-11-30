/**
 * @file Banner.h
 * @brief The screen of the `pash` easter egg: the PassBash logo, centered, in a moving rainbow (ARCHITECTURE.md
 * §12.1).
 * @details Pure: a window size, a frame number and a color depth in, the bytes to write out. The texts are ASCII, so
 * one byte is one column.
 */

#pragma once

#include <pash/console/Style.h>
#include <pash/console/Terminal.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace pash::shell::builtins::banner
{

/**
 * @brief Which logo the screen shows.
 */
enum class Variant : std::uint8_t
{
    Full,    ///< The logo of PassBashPro, 100x21.
    Compact, ///< A small one, for windows too small for the full one, with a hint to enlarge them.
};

/**
 * @brief The full logo when the window has room for it and the hint below it, else the compact one.
 */
Variant Choose(console::TerminalSize size);

/**
 * @brief The smallest window that shows the full logo.
 */
console::TerminalSize FullSize();

/**
 * @brief The bytes that draw one frame, inside synchronized output.
 * @param frame The frame number: the colors move one step a frame, round the rainbow in 100 frames.
 * @param depth The terminal's colors. ColorDepth::None draws the text alone.
 * @param full The whole screen, cleared first: the first frame and after a resize. Otherwise only what moves.
 */
std::string Frame(console::TerminalSize size, std::size_t frame, console::ColorDepth depth, bool full);

/**
 * @brief The screen as plain lines, each centered in the window's width, for a terminal without escape sequences.
 */
std::string PlainText(console::TerminalSize size);

} // namespace pash::shell::builtins::banner
