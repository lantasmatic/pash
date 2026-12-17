/**
 * @file Banner.h
 * @brief The PassBash logo in a rainbow: the screen of the `pash` easter egg, centered and moving (ARCHITECTURE.md
 * §12.1), and the banner the interactive shell prints when it starts (§4.7).
 * @details Pure: a window size, a frame number and a color depth in, the bytes to write out. The logos are ASCII, so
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
 * @param size The window's size.
 * @param frame The frame number: the colors move one step a frame, round the rainbow in 100 frames.
 * @param depth The terminal's colors. ColorDepth::None draws the text alone.
 * @param full The whole screen, cleared first: the first frame and after a resize. Otherwise only what moves.
 */
std::string Frame(console::TerminalSize size, std::size_t frame, console::ColorDepth depth, bool full);

/**
 * @brief The screen as plain lines, each centered in the window's width, for a terminal without escape sequences.
 */
std::string PlainText(console::TerminalSize size);

/**
 * @brief What the start-up banner tells besides the version.
 */
struct PreambleInfo
{
    std::string home;               ///< The data home, as it is: escaped when drawn.
    std::string homeSource;         ///< How it was chosen (ToString(HomeSource)).
    std::size_t plugins = 0;        ///< Plugins loaded, not counting the built-ins.
    std::size_t pluginProblems = 0; ///< Plugins that failed, were rejected or are untrusted.
};

/**
 * @brief The banner the interactive shell prints when it starts: the compact logo in a rainbow that stands still,
 * with the version, the copyright, the data home and the plugins beside it (below it, in a narrow window), then a
 * line on how to get help and leave.
 * @param info What the banner tells: home, plugins and problems.
 * @param size The window's size.
 * @param depth The terminal's colors. ColorDepth::None gives plain text.
 * @return Lines ending in "\r\n", without cursor movement.
 */
std::string Preamble(const PreambleInfo& info, console::TerminalSize size, console::ColorDepth depth);

} // namespace pash::shell::builtins::banner
