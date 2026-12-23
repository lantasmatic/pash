#include "Tokenizer.h"

#include <pash/sdk/Error.h>

#include <charconv>
#include <system_error>
#include <utility>

namespace pash::shell
{

namespace
{

bool IsBlank(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool IsDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}

bool IsNameStart(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool IsNameChar(char c) noexcept
{
    return IsNameStart(c) || IsDigit(c);
}

bool IsNumber(std::string_view text) noexcept
{
    if (text.empty())
    {
        return false;
    }
    for (const char c : text)
    {
        if (!IsDigit(c))
        {
            return false;
        }
    }
    return true;
}

constexpr std::string_view kLiteralDollarHint = "write \\$ or quote with '...' for a literal $";

bool NeedsBackslash(char c) noexcept
{
    return IsBlank(c) || c == '\'' || c == '"' || c == '\\' || c == '$';
}

sdk::Error UsageError(const std::string& message, std::string hint = {})
{
    return sdk::Error(sdk::ExitCode::Usage, message, std::move(hint));
}

/**
 * @brief One pass over a line. Strict mode throws on incomplete input and expands `$`; partial mode never throws and
 * keeps `$` as typed.
 */
class Scanner
{
public:
    Scanner(std::string_view line, const Expansions* expansions, bool partial) noexcept
        : _line(line), _expansions(expansions), _partial(partial)
    {
    }

    PartialLine Run()
    {
        PartialLine result;
        std::size_t i = 0;
        for (;;)
        {
            while (i < _line.size() && IsBlank(_line[i]))
            {
                ++i;
            }
            if (i >= _line.size())
            {
                result.atWordStart = true;
                return result;
            }

            PartialWord word;
            word.begin = i;
            result.openQuote = 0;
            while (i < _line.size() && !IsBlank(_line[i]))
            {
                const char c = _line[i];
                if (c == '\'')
                {
                    i = SingleQuoted(i, word.text, result.openQuote);
                }
                else if (c == '"')
                {
                    i = DoubleQuoted(i, word, result.openQuote);
                }
                else if (c == '\\')
                {
                    if (i + 1 >= _line.size())
                    {
                        if (!_partial)
                        {
                            throw UsageError("the line ends with a backslash");
                        }
                        ++i;
                        break;
                    }
                    word.text += _line[i + 1];
                    i += 2;
                }
                else if (c == '$')
                {
                    i = Dollar(i, word);
                }
                else
                {
                    word.text += c;
                    ++i;
                }
            }
            word.end = i;
            result.words.push_back(std::move(word));
            if (i >= _line.size())
            {
                result.atWordStart = false;
                return result;
            }
        }
    }

private:
    std::size_t SingleQuoted(std::size_t i, std::string& out, char& openQuote)
    {
        const std::size_t close = _line.find('\'', i + 1);
        if (close == std::string_view::npos)
        {
            if (!_partial)
            {
                throw UsageError("unterminated single quote");
            }
            out.append(_line.substr(i + 1));
            openQuote = '\'';
            return _line.size();
        }
        out.append(_line.substr(i + 1, close - i - 1));
        return close + 1;
    }

    std::size_t DoubleQuoted(std::size_t i, PartialWord& word, char& openQuote)
    {
        std::string& out = word.text;
        ++i;
        while (i < _line.size())
        {
            const char c = _line[i];
            if (c == '"')
            {
                return i + 1;
            }
            if (c == '\\' && i + 1 < _line.size() &&
                (_line[i + 1] == '"' || _line[i + 1] == '\\' || _line[i + 1] == '$'))
            {
                out += _line[i + 1];
                i += 2;
            }
            else if (c == '$')
            {
                i = Dollar(i, word);
            }
            else
            {
                out += c;
                ++i;
            }
        }
        if (!_partial)
        {
            throw UsageError("unterminated double quote");
        }
        openQuote = '"';
        return i;
    }

    bool ExpandsResults() const noexcept
    {
        return !_partial && _expansions && _expansions->results;
    }

    bool ExpandsVariables() const noexcept
    {
        return !_partial && _expansions && _expansions->variables;
    }

    void AppendResult(std::string_view digits, PartialWord& word) const
    {
        std::size_t n = 0;
        const auto [last, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        std::optional<std::string> value;
        if (error == std::errc() && last == digits.data() + digits.size())
        {
            value = _expansions->results(n);
        }
        if (!value)
        {
            throw UsageError(
                "no result $" + std::string(digits),
                "'ls', 'find' and 'generate' keep results as $0 to $9, as does 'cat' with cat.results enabled");
        }
        if (word.text.empty() && !value->empty())
        {
            word.startsWithResult = true;
        }
        word.text += *value;
    }

    void AppendVariable(std::string_view name, std::string& out) const
    {
        const std::optional<std::string> value = _expansions->variables(name);
        if (!value)
        {
            throw UsageError("no variable $" + std::string(name), "set it with 'set " + std::string(name) +
                                                                      " VALUE', or " + std::string(kLiteralDollarHint));
        }
        out += *value;
    }

    /**
     * @brief `$` at `i`: append what it expands to, or a literal `$` (what follows is then read as usual).
     */
    std::size_t Dollar(std::size_t i, PartialWord& word)
    {
        std::string& out = word.text;
        const std::size_t next = i + 1;
        const bool results = ExpandsResults();
        const bool variables = ExpandsVariables();

        if (next < _line.size() && _line[next] == '{' && (results || variables))
        {
            const std::size_t close = _line.find('}', next + 1);
            if (close == std::string_view::npos)
            {
                throw UsageError("unterminated ${", std::string(kLiteralDollarHint));
            }
            const std::string_view inner = _line.substr(next + 1, close - next - 1);
            if (results && IsNumber(inner))
            {
                AppendResult(inner, word);
            }
            else if (variables && IsVariableName(inner))
            {
                AppendVariable(inner, out);
            }
            else
            {
                throw UsageError("bad substitution ${" + std::string(inner) + "}", std::string(kLiteralDollarHint));
            }
            return close + 1;
        }

        std::size_t end = next;
        if (next < _line.size() && IsDigit(_line[next]) && results)
        {
            while (end < _line.size() && IsDigit(_line[end]))
            {
                ++end;
            }
            AppendResult(_line.substr(next, end - next), word);
            return end;
        }
        if (next < _line.size() && IsNameStart(_line[next]) && variables)
        {
            while (end < _line.size() && IsNameChar(_line[end]))
            {
                ++end;
            }
            AppendVariable(_line.substr(next, end - next), out);
            return end;
        }
        out += '$';
        return next;
    }

    std::string_view _line;
    const Expansions* _expansions;
    bool _partial;
};

} // namespace

bool IsVariableName(std::string_view text) noexcept
{
    if (text.empty() || text.size() > 64 || !IsNameStart(text.front()))
    {
        return false;
    }
    for (const char c : text)
    {
        if (!IsNameChar(c))
        {
            return false;
        }
    }
    return true;
}

std::vector<std::string> Tokenize(std::string_view line, const ResultLookup& results)
{
    return Tokenize(line, Expansions{ results, {} });
}

std::vector<std::string> Tokenize(std::string_view line, const Expansions& expansions)
{
    PartialLine parsed = Scanner(line, &expansions, false).Run();
    std::vector<std::string> words;
    words.reserve(parsed.words.size());
    for (PartialWord& word : parsed.words)
    {
        // A sole result passed to clip is text, even if it starts with an option or a PEM header.
        if (word.startsWithResult && word.text.starts_with('-') && parsed.words.size() == 2 && words.size() == 1 &&
            (words.front() == "clip" || words.front() == "copy" || words.front() == "cp"))
        {
            words.emplace_back("--");
        }
        words.push_back(std::move(word.text));
    }
    return words;
}

PartialLine TokenizePartial(std::string_view prefix)
{
    return Scanner(prefix, nullptr, true).Run();
}

std::string QuoteWord(std::string_view word)
{
    if (word.empty())
    {
        return "''";
    }
    std::string quoted;
    quoted.reserve(word.size());
    for (const char c : word)
    {
        if (NeedsBackslash(c))
        {
            quoted += '\\';
        }
        quoted += c;
    }
    return quoted;
}

} // namespace pash::shell
