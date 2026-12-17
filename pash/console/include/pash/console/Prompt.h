/**
 * @file Prompt.h
 * @brief Prompt strings in the style of bash's PS1.
 */

#pragma once

#include "pash/console/Export.h"

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace pash::console
{

/**
 * @brief The values a prompt string can show.
 */
struct PromptValues
{
    std::string user; ///< `\u`: for pash, the profile.
    std::string host; ///< `\h` (up to the first dot) and `\H`.
    std::string cwd;  ///< `\w` and `\W`: for pash, the current group.

    /// Shown as `~` at the start of `\w` (and as `\W` when it is the whole of cwd). Unset: no abbreviation.
    std::optional<std::string> home;

    std::string shell = "pash"; ///< `\s`.

    /// `\d \t \T \@ \A`.
    std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

    /// Escapes the application defines itself: called with the letter after a backslash that is not one of the
    /// escapes above. Return nothing to keep the escape as it is. The result is inserted as it is, escape
    /// sequences included, so escape untrusted parts with EscapeControls().
    std::function<std::optional<std::string>(char)> extra;
};

/**
 * @brief Expand a prompt string.
 * @details The escapes of bash's PS1:
 *
 * | Escape | Expands to |
 * |---|---|
 * | `\u` `\h` `\H` `\w` `\W` `\s` | the values above |
 * | `\d` | the date, "Tue May 26" (English, whatever the locale) |
 * | `\t` `\T` `\@` `\A` | the time as 24-hour HH:MM:SS, 12-hour HH:MM:SS, 12-hour am/pm, 24-hour HH:MM |
 * | `\$` | `$` |
 * | `\n` `\e` `\a` `\\` | line feed, escape, bell, backslash |
 * | `\NNN` | the byte with octal value NNN |
 * | `\[` `\]` | start and end of a part that takes no space on screen, such as an escape sequence |
 *
 * Other escapes are kept as they are, as in bash. Substituted values go through EscapeControls(), so a group
 * name cannot drive the terminal.
 * @param ps1 The prompt string to expand.
 * @param values The values the escapes expand to.
 * @param color Keep SGR (color) sequences; false removes them, honouring NO_COLOR and `--color never`.
 * @return The prompt. `\[` and `\]` become the zero-width markers of Text.h, which the line editor understands.
 */
PASH_CONSOLE_API std::string ExpandPrompt(std::string_view ps1, const PromptValues& values, bool color);

} // namespace pash::console
