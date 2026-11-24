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

bool NeedsBackslash(char c) noexcept
{
    return IsBlank(c) || c == '\'' || c == '"' || c == '\\' || c == '$';
}

sdk::Error UsageError(const std::string& message, std::string hint = {})
{
    return sdk::Error(sdk::ExitCode::Usage, message, std::move(hint));
}

/**
 * @brief One pass over a line. Strict mode throws on incomplete input and expands `$N`; partial mode never throws and
 * keeps `$N` as typed.
 */
class Scanner
{
public:
    Scanner(std::string_view line, const ResultLookup* results, bool partial) noexcept
        : _line(line), _results(results), _partial(partial)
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
                    i = DoubleQuoted(i, word.text, result.openQuote);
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
                    i = Dollar(i, word.text);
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

    std::size_t DoubleQuoted(std::size_t i, std::string& out, char& openQuote)
    {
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
                i = Dollar(i, out);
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

    /**
     * @brief `$N` at `i`: append result N, or a literal `$` (the digits then follow as ordinary characters).
     */
    std::size_t Dollar(std::size_t i, std::string& out)
    {
        std::size_t end = i + 1;
        while (end < _line.size() && IsDigit(_line[end]))
        {
            ++end;
        }
        if (end == i + 1 || _partial || !_results || !*_results)
        {
            out += '$';
            return i + 1;
        }

        const std::string_view digits = _line.substr(i + 1, end - i - 1);
        std::size_t n = 0;
        const auto [last, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        std::optional<std::string> value;
        if (error == std::errc() && last == digits.data() + digits.size())
        {
            value = (*_results)(n);
        }
        if (!value)
        {
            throw UsageError("no result $" + std::string(digits), "'ls' and 'find' number their results");
        }
        out += *value;
        return end;
    }

    std::string_view _line;
    const ResultLookup* _results;
    bool _partial;
};

} // namespace

std::vector<std::string> Tokenize(std::string_view line, const ResultLookup& results)
{
    PartialLine parsed = Scanner(line, &results, false).Run();
    std::vector<std::string> words;
    words.reserve(parsed.words.size());
    for (PartialWord& word : parsed.words)
    {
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
