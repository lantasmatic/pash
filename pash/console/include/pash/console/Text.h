/**
 * @file Text.h
 * @brief UTF-8 and terminal display width.
 */

#pragma once

#include "pash/console/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace pash::console
{

/// What invalid UTF-8 decodes to.
inline constexpr char32_t kReplacementCharacter = U'�';

/// Opens a zero-width region in prompt text, like readline's RL_PROMPT_START_IGNORE. PS1's `\[` expands to it.
inline constexpr char kZeroWidthStart = '\x01';

/// Closes a zero-width region. PS1's `\]` expands to it.
inline constexpr char kZeroWidthEnd = '\x02';

/**
 * @brief One decoded code point.
 */
struct Utf8Char
{
    char32_t codepoint = 0;
    std::size_t length = 0; ///< Bytes consumed: 0 only for empty input.
};

/**
 * @brief Decode the code point at the start of some text.
 * @details An invalid, overlong, surrogate or truncated sequence decodes to U+FFFD with a length of 1, so decoding
 * always makes progress and resumes at the next byte.
 */
PASH_CONSOLE_API Utf8Char DecodeUtf8(std::string_view text) noexcept;

/**
 * @brief Append the UTF-8 encoding of a code point. Surrogates and values above U+10FFFF become U+FFFD.
 */
PASH_CONSOLE_API void AppendUtf8(std::string& out, char32_t codepoint);

/**
 * @brief Encode a code point into a buffer of four bytes.
 * @return The number of bytes written (1-4).
 */
PASH_CONSOLE_API std::size_t EncodeUtf8(char32_t codepoint, char* out) noexcept;

/**
 * @brief Whether the text is valid UTF-8.
 */
PASH_CONSOLE_API bool IsValidUtf8(std::string_view text) noexcept;

/**
 * @brief The number of terminal cells a code point takes, as wcwidth-based terminals count it.
 * @return 0 for control characters, combining marks, format characters and Hangul medial jamo; 2 for East Asian
 * wide and fullwidth characters and emoji; 1 otherwise.
 */
PASH_CONSOLE_API int CodepointWidth(char32_t codepoint) noexcept;

/**
 * @brief The Unicode version of the width table.
 */
PASH_CONSOLE_API const char* UnicodeVersion() noexcept;

/**
 * @brief The length of the terminal escape sequence at the start of some text.
 * @details Recognises CSI (`ESC [ … final`), OSC, DCS, SOS, PM and APC strings (ended by BEL or `ESC \`), and
 * two-byte escapes with optional intermediates. An unterminated sequence runs to the end of the text.
 * @return 0 if the text does not start with ESC.
 */
PASH_CONSOLE_API std::size_t EscapeSequenceLength(std::string_view text) noexcept;

/**
 * @brief The number of cells the text takes on one terminal line.
 * @details The sum of the code point widths. Escape sequences and `\x01…\x02` regions take no width, nor do
 * control characters.
 */
PASH_CONSOLE_API std::size_t DisplayWidth(std::string_view text) noexcept;

/**
 * @brief The longest beginning of plain text (no escape sequences) that fits in `width` cells, cut between
 * clusters.
 */
PASH_CONSOLE_API std::string_view FitWidth(std::string_view text, std::size_t width) noexcept;

/**
 * @brief The byte offset of the next cursor stop after `offset`: one base character and the zero-width code points
 * attached to it (combining marks, variation selectors, a ZWJ and the character it joins, a flag's second regional
 * indicator).
 * @return text.size() at the end.
 */
PASH_CONSOLE_API std::size_t NextCluster(std::string_view text, std::size_t offset) noexcept;

/**
 * @brief The byte offset of the cursor stop before `offset`, the inverse of NextCluster().
 * @return 0 at the start.
 */
PASH_CONSOLE_API std::size_t PrevCluster(std::string_view text, std::size_t offset) noexcept;

/**
 * @brief Remove every escape sequence and zero-width marker.
 */
PASH_CONSOLE_API std::string StripEscapes(std::string_view text);

/**
 * @brief Make untrusted text safe to show on a terminal.
 * @details C0 controls and DEL become caret notation (`^[`, `^?`), C1 controls become `\u009b`-style escapes, and
 * bytes that are not UTF-8 become `\xff`-style escapes. Vault data shown this way cannot move the cursor, set the
 * window title or write the clipboard (OSC 52).
 * @param text The untrusted text to escape.
 * @param allowLineBreaks Keep line feeds (and tabs) as they are.
 */
PASH_CONSOLE_API std::string EscapeControls(std::string_view text, bool allowLineBreaks = false);

/// Byte range of an HTTP(S) URL, or npos and zero if none was found.
struct UrlMatch
{
    std::size_t position = std::string_view::npos;
    std::size_t length = 0;
};

/// Find the next web link in plain display text, excluding surrounding prose punctuation.
PASH_CONSOLE_API UrlMatch FindUrl(std::string_view text, std::size_t start = 0) noexcept;

} // namespace pash::console
