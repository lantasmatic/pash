/**
 * @file Tokenizer.h
 * @brief Splits a REPL line into words, the way a POSIX shell does, and expands `$N` and `$NAME` (ARCHITECTURE.md
 * §4.7).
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
 * @brief Looks up result N (0-based) for `$N`. Returns nothing if there is no such result.
 */
using ResultLookup = std::function<std::optional<std::string>(std::size_t n)>;

/**
 * @brief Looks up the shell variable NAME for `$NAME`. Returns nothing if it is not set.
 */
using VariableLookup = std::function<std::optional<std::string>(std::string_view name)>;

/**
 * @brief What `$` expands to. Each form is expanded only if its lookup is given; otherwise it stays literal.
 */
struct Expansions
{
    ResultLookup results;     ///< `$N` and `${N}`
    VariableLookup variables; ///< `$NAME` and `${NAME}`
};

/**
 * @brief Whether the text is a variable name: `[A-Za-z_][A-Za-z0-9_]*`, at most 64 characters.
 */
bool IsVariableName(std::string_view text) noexcept;

/**
 * @brief Split a line into words.
 * @param line The line to split.
 * @details
 * - Blanks (space, tab, line breaks) separate words.
 * - `'...'` is literal. `"..."` is literal except that a backslash escapes `"`, `\` and `$`, and `$` expands.
 * - Outside quotes, a backslash makes the next character literal.
 * - Outside single quotes, `$N` (N = 0 to 9) is replaced by result N, and `$NAME` by the shell variable NAME.
 *   `${N}` and `${NAME}` do the same where letters follow (`${user}s`). The replacement always stays inside its word,
 *   whatever it contains, so a path with spaces is never split.
 * - `\$` is a literal dollar, and so is a `$` followed by anything else (`$`, `$-`, `$/`).
 * - `''` and `""` make an empty word.
 * - `#` has no special meaning, so a field may be called `#2`.
 * @param expansions How to expand `$`. Without lookups everything is literal (used to split `password-command`).
 * @throws sdk::Error With ExitCode::Usage for an unterminated quote, a trailing backslash, an unknown `$N` or
 * `$NAME`, or a malformed `${...}`. Errors a lookup throws pass through.
 */
std::vector<std::string> Tokenize(std::string_view line, const Expansions& expansions = {});

/**
 * @brief Tokenize() with `$N` only.
 */
std::vector<std::string> Tokenize(std::string_view line, const ResultLookup& results);

/**
 * @brief A word of a line that may be incomplete, as the completer sees it.
 */
struct PartialWord
{
    std::string text;              ///< The word with quotes and escapes removed. `$N` and `$NAME` are kept as typed.
    std::size_t begin = 0;         ///< Byte offset of the word in the line, its opening quote included.
    std::size_t end = 0;           ///< Byte offset just after the word.
    bool startsWithResult = false; ///< The first characters came from a result expansion.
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
