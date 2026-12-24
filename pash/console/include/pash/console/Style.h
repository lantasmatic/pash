/**
 * @file Style.h
 * @brief Colors and text attributes (SGR), and when to use them.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/Text.h"

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>

namespace pash::console
{

/**
 * @brief When to color output (`--color`, `color` in .pash.conf).
 */
enum class ColorPolicy : std::uint8_t
{
    Auto,   ///< Only on a terminal, unless NO_COLOR is set or TERM is dumb.
    Always, ///< Even into a pipe or file.
    Never,
};

/**
 * @brief How many colors a stream can show. None means no escape sequences at all.
 */
enum class ColorDepth : std::uint8_t
{
    None,
    Basic,     ///< The 16 standard colors.
    Indexed,   ///< The 256-color palette.
    TrueColor, ///< 24-bit RGB.
};

/**
 * @brief A foreground or background color.
 */
struct Color
{
    enum class Kind : std::uint8_t
    {
        Default,
        Basic,   ///< value 0-15: black, red, green, yellow, blue, magenta, cyan, white, then the bright ones.
        Indexed, ///< value 0-255 of the 256-color palette.
        Rgb,
    };

    Kind kind = Kind::Default;
    std::uint8_t value = 0;
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;

    static constexpr Color Basic(std::uint8_t index) noexcept
    {
        return { Kind::Basic, static_cast<std::uint8_t>(index & 0x0F) };
    }

    static constexpr Color Indexed(std::uint8_t index) noexcept
    {
        return { Kind::Indexed, index };
    }

    static constexpr Color Rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept
    {
        return { Kind::Rgb, 0, r, g, b };
    }

    friend constexpr bool operator==(const Color&, const Color&) noexcept = default;
};

/// The 16 standard colors.
namespace color
{
inline constexpr Color Black = Color::Basic(0);
inline constexpr Color Red = Color::Basic(1);
inline constexpr Color Green = Color::Basic(2);
inline constexpr Color Yellow = Color::Basic(3);
inline constexpr Color Blue = Color::Basic(4);
inline constexpr Color Magenta = Color::Basic(5);
inline constexpr Color Cyan = Color::Basic(6);
inline constexpr Color White = Color::Basic(7);
inline constexpr Color BrightBlack = Color::Basic(8);
inline constexpr Color BrightRed = Color::Basic(9);
inline constexpr Color BrightGreen = Color::Basic(10);
inline constexpr Color BrightYellow = Color::Basic(11);
inline constexpr Color BrightBlue = Color::Basic(12);
inline constexpr Color BrightMagenta = Color::Basic(13);
inline constexpr Color BrightCyan = Color::Basic(14);
inline constexpr Color BrightWhite = Color::Basic(15);
} // namespace color

/**
 * @brief Colors and attributes for a piece of text. Build one with the chained setters:
 * `Style().Fg(color::Red).Bold()`.
 */
struct Style
{
    Color foreground;
    Color background;
    bool bold = false;
    bool dim = false;
    bool italic = false;
    bool underline = false;
    bool reverse = false;

    constexpr Style Fg(Color color) const noexcept
    {
        Style style = *this;
        style.foreground = color;
        return style;
    }

    constexpr Style Bg(Color color) const noexcept
    {
        Style style = *this;
        style.background = color;
        return style;
    }

    constexpr Style Bold() const noexcept
    {
        Style style = *this;
        style.bold = true;
        return style;
    }

    constexpr Style Dim() const noexcept
    {
        Style style = *this;
        style.dim = true;
        return style;
    }

    constexpr Style Italic() const noexcept
    {
        Style style = *this;
        style.italic = true;
        return style;
    }

    constexpr Style Underline() const noexcept
    {
        Style style = *this;
        style.underline = true;
        return style;
    }

    constexpr Style Reverse() const noexcept
    {
        Style style = *this;
        style.reverse = true;
        return style;
    }

    constexpr bool IsPlain() const noexcept
    {
        return *this == Style();
    }

    friend constexpr bool operator==(const Style&, const Style&) noexcept = default;
};

/// The styles pash uses for the same things everywhere.
namespace styles
{
inline constexpr Style Error = Style().Fg(color::Red).Bold();
inline constexpr Style Warning = Style().Fg(color::Yellow).Bold();
inline constexpr Style Hint = Style().Fg(color::Cyan);
inline constexpr Style Link = Style().Fg(color::BrightBlue).Underline();
inline constexpr Style Success = Style().Fg(color::Green).Bold();
inline constexpr Style Muted = Style().Dim();
inline constexpr Style Strong = Style().Bold();
inline constexpr Style Selected = Style().Fg(color::Cyan).Bold();
inline constexpr Style Group = Style().Fg(color::Blue).Bold();
inline constexpr Style Entry = Style().Fg(color::Green);
inline constexpr Style Field = Style().Fg(color::Yellow);
inline constexpr Style Sensitive = Style().Fg(color::Magenta);
} // namespace styles

/**
 * @brief Decide how many colors a stream gets. Pure, so it can be tested; Console reads the environment.
 * @param policy The user's choice.
 * @param isTerminal Whether the stream is a terminal.
 * @param term The TERM environment variable ("" if unset).
 * @param colorTerm The COLORTERM environment variable ("" if unset).
 * @param noColor The NO_COLOR environment variable ("" if unset). Only a non-empty value counts (no-color.org).
 */
PASH_CONSOLE_API ColorDepth ResolveColor(ColorPolicy policy, bool isTerminal, std::string_view term,
                                         std::string_view colorTerm, std::string_view noColor) noexcept;

/**
 * @brief The SGR escape sequence that switches to a style, for a given color depth.
 * @details Colors the depth cannot show are approximated: RGB by the 256-color palette, which is approximated by
 * the 16 standard colors.
 * @return "" for a plain style or ColorDepth::None.
 */
PASH_CONSOLE_API std::string Sgr(const Style& style, ColorDepth depth);

/// The SGR sequence that resets every attribute.
inline constexpr std::string_view kSgrReset = "\x1b[0m";

/**
 * @brief Text in a style: the SGR sequence, the text, then a reset. Just the text for ColorDepth::None.
 */
PASH_CONSOLE_API std::string Paint(std::string_view text, const Style& style, ColorDepth depth);

/**
 * @brief Set how many colors a stream gets. Console does this for its streams; tests can do it for string streams.
 * @details Stored in the stream itself (std::ios_base::iword), so styled output works on any std::ostream&.
 */
PASH_CONSOLE_API void EnableColor(std::ios_base& stream, ColorDepth depth);

/**
 * @brief How many colors a stream gets. ColorDepth::None unless EnableColor() was called on it.
 */
PASH_CONSOLE_API ColorDepth ColorOf(std::ios_base& stream);

/**
 * @brief Text to write in a style: `out << Styled{ "failed", styles::Error }`.
 * @details Writes plain text into streams without color, so it is always safe to use.
 * @warning Holds a view: the text must outlive the expression.
 */
struct Styled
{
    std::string_view text;
    Style style;
};

PASH_CONSOLE_API std::ostream& operator<<(std::ostream& out, const Styled& styled);

/// Display HTTP(S) URLs in the link style. As with Styled, escape untrusted text before use.
struct LinkedText
{
    std::string_view text;
    Style style = {};

    /// Visit nonempty spans without inserting terminal escapes, e.g. for ListView.
    template <class Visitor>
    void ForEachSpan(Visitor visit) const
    {
        std::size_t at = 0;
        while (at < text.size())
        {
            const auto [position, length] = FindUrl(text, at);
            if (position != at)
            {
                visit(Styled{ text.substr(at, position - at), style });
            }
            if (length == 0)
            {
                break;
            }
            visit(Styled{ text.substr(position, length), styles::Link });
            at = position + length;
        }
    }
};

PASH_CONSOLE_API std::ostream& operator<<(std::ostream& out, const LinkedText& linked);

} // namespace pash::console
