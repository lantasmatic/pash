/**
 * @file Tokenizer.h
 * @brief Splits a REPL line into words, the way a POSIX shell does, and expands `$N` (ARCHITECTURE.md §4.7).
 */

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief Looks up result N (1-based) for `$N`. Returns nothing if there is no such result.
 */
using ResultLookup = std::function<std::optional<std::string>(std::size_t n)>;

/**
 * @brief Split a line into words.
 * @details
 * - Blanks (space, tab, line breaks) separate words.
 * - `'...'` is literal. `"..."` is literal except that a backslash escapes `"`, `\` and `$`.
 * - Outside quotes, a backslash makes the next character literal.
 * - `$N` (N = 1, 2, ...) outside single quotes is replaced by result N. The replacement always stays inside its word,
 *   whatever it contains, so a path with spaces is never split. `\$` is a literal dollar, and so is a `$` that is not
 *   followed by a digit.
 * - `''` and `""` make an empty word.
 * - `#` has no special meaning: field selectors look like `#2`.
 * @param results Looks up `$N`; without it, `$N` is literal (used to split `password-command`).
 * @throws sdk::Error With ExitCode::Usage for an unterminated quote, a trailing backslash or an unknown `$N`.
 */
std::vector<std::string> Tokenize(std::string_view line, const ResultLookup& results = {});

/**
 * @brief A word of a line that may be incomplete, as the completer sees it.
 */
struct PartialWord
{
    std::string text;      ///< The word with quotes and escapes removed. `$N` is kept as typed.
    std::size_t begin = 0; ///< Byte offset of the word in the line, its opening quote included.
    std::size_t end = 0;   ///< Byte offset just after the word.
};

/**
 * @brief The words of the text before the cursor.
 */
struct PartialLine
{
    std::vector<PartialWord> words;
    bool atWordStart = true; ///< The cursor follows a blank (or the line is empty): a new, empty word starts there.
    char openQuote = 0;      ///< `'` or `"` if the last word is inside an unterminated quote, otherwise 0.
};

/**
 * @brief Split the text before the cursor, without ever failing: unterminated quotes and a trailing backslash are
 * taken as typed so far.
 */
PartialLine TokenizePartial(std::string_view prefix);

/**
 * @brief Quote a word so that Tokenize() reads it back exactly. Plain words stay as they are; others get backslashes
 * before the characters that need them, the way bash completes file names.
 */
std::string QuoteWord(std::string_view word);

} // namespace pash::shell
