#include "pash/console/Text.h"

#include "WidthTable.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace pash::console
{

namespace
{

constexpr char kEscape = '\x1B';
constexpr char32_t kZeroWidthJoiner = 0x200D;

bool IsContinuation(unsigned char byte) noexcept
{
    return (byte & 0xC0) == 0x80;
}

template <std::size_t N>
bool InTable(const detail::CodepointRange (&table)[N], char32_t codepoint) noexcept
{
    const auto* end = std::end(table);
    const auto* it =
        std::upper_bound(std::begin(table), end, codepoint,
                         [](char32_t value, const detail::CodepointRange& range) { return value < range.first; });
    return it != std::begin(table) && codepoint <= std::prev(it)->last;
}

bool IsRegionalIndicator(char32_t codepoint) noexcept
{
    return codepoint >= 0x1F1E6 && codepoint <= 0x1F1FF;
}

bool IsControl(char32_t codepoint) noexcept
{
    return codepoint < 0x20 || (codepoint >= 0x7F && codepoint < 0xA0);
}

// A code point that attaches to the one before it: a mark, a variation selector, a joiner.
bool Extends(char32_t codepoint) noexcept
{
    return !IsControl(codepoint) && CodepointWidth(codepoint) == 0;
}

// Invalid input decodes to U+FFFD with length 1; a real U+FFFD is three bytes long.
bool IsInvalid(const Utf8Char& decoded) noexcept
{
    return decoded.codepoint == kReplacementCharacter && decoded.length == 1;
}

void AppendHex(std::string& out, const char* prefix, unsigned value, int digits)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    out += prefix;
    for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4)
    {
        out += kDigits[(value >> shift) & 0xF];
    }
}

} // namespace

Utf8Char DecodeUtf8(std::string_view text) noexcept
{
    if (text.empty())
    {
        return {};
    }
    const auto lead = static_cast<unsigned char>(text[0]);
    if (lead < 0x80)
    {
        return { lead, 1 };
    }

    std::size_t length = 0;
    char32_t minimum = 0;
    char32_t codepoint = 0;
    if (lead >= 0xC2 && lead <= 0xDF)
    {
        length = 2;
        minimum = 0x80;
        codepoint = lead & 0x1F;
    }
    else if (lead >= 0xE0 && lead <= 0xEF)
    {
        length = 3;
        minimum = 0x800;
        codepoint = lead & 0x0F;
    }
    else if (lead >= 0xF0 && lead <= 0xF4)
    {
        length = 4;
        minimum = 0x10000;
        codepoint = lead & 0x07;
    }
    else
    {
        return { kReplacementCharacter, 1 };
    }

    if (text.size() < length)
    {
        return { kReplacementCharacter, 1 };
    }
    for (std::size_t i = 1; i < length; ++i)
    {
        const auto byte = static_cast<unsigned char>(text[i]);
        if (!IsContinuation(byte))
        {
            return { kReplacementCharacter, 1 };
        }
        codepoint = (codepoint << 6) | (byte & 0x3F);
    }
    if (codepoint < minimum || codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF))
    {
        return { kReplacementCharacter, 1 };
    }
    return { codepoint, length };
}

std::size_t EncodeUtf8(char32_t codepoint, char* out) noexcept
{
    if (codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF))
    {
        codepoint = kReplacementCharacter;
    }
    if (codepoint < 0x80)
    {
        out[0] = static_cast<char>(codepoint);
        return 1;
    }
    if (codepoint < 0x800)
    {
        out[0] = static_cast<char>(0xC0 | (codepoint >> 6));
        out[1] = static_cast<char>(0x80 | (codepoint & 0x3F));
        return 2;
    }
    if (codepoint < 0x10000)
    {
        out[0] = static_cast<char>(0xE0 | (codepoint >> 12));
        out[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
        out[2] = static_cast<char>(0x80 | (codepoint & 0x3F));
        return 3;
    }
    out[0] = static_cast<char>(0xF0 | (codepoint >> 18));
    out[1] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
    out[2] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    out[3] = static_cast<char>(0x80 | (codepoint & 0x3F));
    return 4;
}

void AppendUtf8(std::string& out, char32_t codepoint)
{
    char buffer[4];
    out.append(buffer, EncodeUtf8(codepoint, buffer));
}

bool IsValidUtf8(std::string_view text) noexcept
{
    while (!text.empty())
    {
        const Utf8Char decoded = DecodeUtf8(text);
        if (IsInvalid(decoded))
        {
            return false;
        }
        text.remove_prefix(decoded.length);
    }
    return true;
}

int CodepointWidth(char32_t codepoint) noexcept
{
    if (IsControl(codepoint))
    {
        return 0;
    }
    if (codepoint < 0x300)
    {
        return 1;
    }
    if (InTable(detail::kZeroWidth, codepoint))
    {
        return 0;
    }
    if (InTable(detail::kWide, codepoint))
    {
        return 2;
    }
    return 1;
}

const char* UnicodeVersion() noexcept
{
    return detail::kUnicodeVersion;
}

std::size_t EscapeSequenceLength(std::string_view text) noexcept
{
    const std::size_t size = text.size();
    if (size == 0 || text[0] != kEscape)
    {
        return 0;
    }
    if (size == 1)
    {
        return 1;
    }

    const char kind = text[1];
    if (kind == '[')
    {
        for (std::size_t i = 2; i < size; ++i)
        {
            const auto byte = static_cast<unsigned char>(text[i]);
            if (byte >= 0x40 && byte <= 0x7E)
            {
                return i + 1;
            }
            if (byte < 0x20 || byte > 0x7E)
            {
                return i; // malformed: stop before the stray byte
            }
        }
        return size;
    }
    if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' || kind == '_')
    {
        for (std::size_t i = 2; i < size; ++i)
        {
            if (text[i] == '\x07')
            {
                return i + 1;
            }
            if (text[i] == kEscape)
            {
                return (i + 1 < size && text[i + 1] == '\\') ? i + 2 : i;
            }
        }
        return size;
    }

    std::size_t i = 1;
    while (i < size && static_cast<unsigned char>(text[i]) >= 0x20 && static_cast<unsigned char>(text[i]) <= 0x2F)
    {
        ++i;
    }
    if (i < size && static_cast<unsigned char>(text[i]) >= 0x30 && static_cast<unsigned char>(text[i]) <= 0x7E)
    {
        return i + 1;
    }
    return i;
}

std::size_t DisplayWidth(std::string_view text) noexcept
{
    std::size_t width = 0;
    std::size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == kEscape)
        {
            i += EscapeSequenceLength(text.substr(i));
            continue;
        }
        if (c == kZeroWidthStart)
        {
            const std::size_t end = text.find(kZeroWidthEnd, i + 1);
            i = end == std::string_view::npos ? text.size() : end + 1;
            continue;
        }
        const Utf8Char decoded = DecodeUtf8(text.substr(i));
        width += static_cast<std::size_t>(CodepointWidth(decoded.codepoint));
        i += decoded.length;
    }
    return width;
}

std::string_view FitWidth(std::string_view text, std::size_t width) noexcept
{
    std::size_t used = 0;
    std::size_t position = 0;
    while (position < text.size())
    {
        const std::size_t next = NextCluster(text, position);
        std::size_t cells = 0;
        for (std::size_t i = position; i < next;)
        {
            const Utf8Char decoded = DecodeUtf8(text.substr(i));
            cells += static_cast<std::size_t>(CodepointWidth(decoded.codepoint));
            i += decoded.length;
        }
        if (used + cells > width)
        {
            break;
        }
        used += cells;
        position = next;
    }
    return text.substr(0, position);
}

std::size_t NextCluster(std::string_view text, std::size_t offset) noexcept
{
    if (offset >= text.size())
    {
        return text.size();
    }
    Utf8Char decoded = DecodeUtf8(text.substr(offset));
    std::size_t position = offset + decoded.length;
    char32_t previous = decoded.codepoint;
    int regionalIndicators = IsRegionalIndicator(previous) ? 1 : 0;

    while (position < text.size())
    {
        decoded = DecodeUtf8(text.substr(position));
        const bool joined = previous == kZeroWidthJoiner && !IsControl(decoded.codepoint);
        const bool flag = regionalIndicators == 1 && IsRegionalIndicator(decoded.codepoint);
        if (!joined && !flag && !Extends(decoded.codepoint))
        {
            break;
        }
        if (flag)
        {
            regionalIndicators = 2;
        }
        position += decoded.length;
        previous = decoded.codepoint;
    }
    return position;
}

std::size_t PrevCluster(std::string_view text, std::size_t offset) noexcept
{
    if (offset == 0 || text.empty())
    {
        return 0;
    }
    offset = std::min(offset, text.size());
    // Clusters never span a line break, so scanning from the start of the line finds the boundary.
    const std::size_t newline = text.rfind('\n', offset - 1);
    std::size_t position = newline == std::string_view::npos ? 0 : newline + 1;
    if (position == offset)
    {
        return offset - 1; // the cursor is right after the line break: step over it
    }
    std::size_t previous = position;
    while (position < offset)
    {
        previous = position;
        position = NextCluster(text, position);
    }
    return previous;
}

std::string StripEscapes(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == kEscape)
        {
            i += EscapeSequenceLength(text.substr(i));
        }
        else if (c == kZeroWidthStart || c == kZeroWidthEnd)
        {
            ++i;
        }
        else
        {
            out += c;
            ++i;
        }
    }
    return out;
}

std::string EscapeControls(std::string_view text, bool allowLineBreaks)
{
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size())
    {
        const Utf8Char decoded = DecodeUtf8(text.substr(i));
        const char32_t cp = decoded.codepoint;
        if (IsInvalid(decoded))
        {
            AppendHex(out, "\\x", static_cast<unsigned char>(text[i]), 2);
        }
        else if (cp < 0x20 || cp == 0x7F)
        {
            if (allowLineBreaks && (cp == '\n' || cp == '\t'))
            {
                out += static_cast<char>(cp);
            }
            else
            {
                out += '^';
                out += static_cast<char>(cp ^ 0x40);
            }
        }
        else if (cp >= 0x80 && cp < 0xA0)
        {
            AppendHex(out, "\\u", static_cast<unsigned>(cp), 4);
        }
        else
        {
            out.append(text.substr(i, decoded.length));
        }
        i += decoded.length;
    }
    return out;
}

UrlMatch FindUrl(std::string_view text, std::size_t start) noexcept
{
    const auto word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    for (std::size_t i = start; i < text.size(); ++i)
    {
        if ((text[i] != 'h' && text[i] != 'H') || (i && word(text[i - 1])))
        {
            continue;
        }
        const std::string_view tail = text.substr(i);
        if (tail.size() < 8 || (tail[1] != 't' && tail[1] != 'T') || (tail[2] != 't' && tail[2] != 'T') ||
            (tail[3] != 'p' && tail[3] != 'P'))
        {
            continue;
        }
        const std::size_t scheme = tail[4] == 's' || tail[4] == 'S' ? 5 : 4;
        if (!tail.substr(scheme).starts_with("://"))
        {
            continue;
        }
        const std::size_t host = i + scheme + 3;
        std::size_t end = host;
        std::size_t parentheses = 0;
        std::size_t brackets = 0;
        for (; end < text.size(); ++end)
        {
            const char c = text[end];
            if (static_cast<unsigned char>(c) <= ' ' || c == '\x7f' ||
                std::string_view("<>\"'`{}").find(c) != std::string_view::npos)
            {
                break;
            }
            if (c == '(')
            {
                ++parentheses;
            }
            else if (c == ')')
            {
                if (parentheses == 0)
                {
                    break;
                }
                --parentheses;
            }
            else if (c == '[')
            {
                ++brackets;
            }
            else if (c == ']')
            {
                if (brackets == 0)
                {
                    break;
                }
                --brackets;
            }
        }
        while (end > host && std::string_view(".,;:!?").find(text[end - 1]) != std::string_view::npos)
        {
            --end;
        }
        const auto body = text.substr(host, end - host);
        auto authority = body.substr(0, body.find_first_of("/?#"));
        if (const auto at = authority.rfind('@'); at != std::string_view::npos)
        {
            authority.remove_prefix(at + 1);
        }
        if (!authority.empty() && authority.front() != ':')
        {
            return { i, end - i };
        }
        i = end - 1;
    }
    return {};
}

} // namespace pash::console
