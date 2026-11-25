#include "pash/core/Names.h"

#include "pash/core/Error.h"

#include "Text.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace pash::core
{

namespace
{

/**
 * @brief The length of the well-formed UTF-8 sequence at the start of text, or 0 if it is malformed (RFC 3629 §4).
 */
std::size_t SequenceLength(std::string_view text) noexcept
{
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(text[i]); };
    const std::uint8_t lead = byte(0);
    if (lead < 0x80)
    {
        return 1;
    }

    std::size_t length = 0;
    std::uint8_t low = 0x80; // the allowed range of the second byte; the others are always 80..BF
    std::uint8_t high = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF)
    {
        length = 2;
    }
    else if (lead >= 0xE0 && lead <= 0xEF)
    {
        length = 3;
        if (lead == 0xE0)
        {
            low = 0xA0; // no overlong forms
        }
        else if (lead == 0xED)
        {
            high = 0x9F; // no surrogates
        }
    }
    else if (lead >= 0xF0 && lead <= 0xF4)
    {
        length = 4;
        if (lead == 0xF0)
        {
            low = 0x90; // no overlong forms
        }
        else if (lead == 0xF4)
        {
            high = 0x8F; // nothing above U+10FFFF
        }
    }
    else
    {
        return 0; // a continuation byte, C0, C1 or F5..FF
    }

    if (text.size() < length || byte(1) < low || byte(1) > high)
    {
        return 0;
    }
    for (std::size_t i = 2; i < length; ++i)
    {
        if (byte(i) < 0x80 || byte(i) > 0xBF)
        {
            return 0;
        }
    }
    return length;
}

void CheckText(std::string_view text, std::string_view what)
{
    if (!IsValidUtf8(text))
    {
        throw InvalidName("invalid " + std::string(what) + " " + detail::Quote(text) + ": it is not valid UTF-8");
    }
    if (detail::HasControl(text, false))
    {
        throw InvalidName("invalid " + std::string(what) + " " + detail::Quote(text) +
                          ": it contains a control character");
    }
}

} // namespace

bool IsValidUtf8(std::string_view text) noexcept
{
    while (!text.empty())
    {
        const std::size_t length = SequenceLength(text);
        if (length == 0)
        {
            return false;
        }
        text.remove_prefix(length);
    }
    return true;
}

void ValidateNodeName(std::string_view name)
{
    if (name.empty())
    {
        throw InvalidName("a name must not be empty");
    }
    if (name == "." || name == "..")
    {
        throw InvalidName("invalid name " + detail::Quote(name) + ": '.' and '..' are reserved");
    }
    if (name.find('/') != std::string_view::npos)
    {
        throw InvalidName("invalid name " + detail::Quote(name) + ": it must not contain '/'");
    }
    CheckText(name, "name");
}

void ValidateFieldName(std::string_view name)
{
    if (name.empty())
    {
        throw InvalidName("a field name must not be empty");
    }
    if (IsFieldIndexSelector(name))
    {
        throw InvalidName("invalid field name " + detail::Quote(name) + ": a number addresses a field by position");
    }
    CheckText(name, "field name");
}

void ValidateFieldValue(std::string_view value)
{
    // Never quote the value: it may be a secret.
    if (!IsValidUtf8(value))
    {
        throw InvalidValue("the value is not valid UTF-8");
    }
    if (detail::HasControl(value, true))
    {
        throw InvalidValue("the value contains a control character other than tab or a line break");
    }
}

bool GuessSensitive(std::string_view fieldName) noexcept
{
    static constexpr std::array<std::string_view, 7> kPatterns = { "password", "passwd", "pwd", "pin",
                                                                   "token",    "secret", "key" };
    const auto equalIgnoringCase = [](char a, char b) {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        return lower(a) == lower(b);
    };
    return std::any_of(kPatterns.begin(), kPatterns.end(), [&](std::string_view pattern) {
        return std::search(fieldName.begin(), fieldName.end(), pattern.begin(), pattern.end(), equalIgnoringCase) !=
               fieldName.end();
    });
}

bool IsFieldIndexSelector(std::string_view text) noexcept
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

std::optional<std::size_t> ParseFieldIndex(std::string_view text) noexcept
{
    if (!IsFieldIndexSelector(text))
    {
        return std::nullopt;
    }
    std::size_t position = 0;
    for (const char digit : text)
    {
        if (position > (std::numeric_limits<std::size_t>::max() - 9) / 10)
        {
            return std::nullopt;
        }
        position = position * 10 + static_cast<std::size_t>(digit - '0');
    }
    return position;
}

namespace detail
{

std::string Quote(std::string_view text)
{
    std::string quoted = "'";
    while (!text.empty())
    {
        const std::size_t length = SequenceLength(text);
        const bool isControl = length == 0 || HasControl(text.substr(0, length), false);
        if (isControl)
        {
            // Escape one byte and resynchronise on the next.
            static constexpr char kHex[] = "0123456789abcdef";
            const auto byte = static_cast<std::uint8_t>(text.front());
            quoted += "\\x";
            quoted += kHex[byte >> 4];
            quoted += kHex[byte & 0x0F];
            text.remove_prefix(1);
        }
        else
        {
            quoted.append(text.substr(0, length));
            text.remove_prefix(length);
        }
    }
    quoted += '\'';
    return quoted;
}

std::string Quote(const VaultPath& path)
{
    return "'" + path.ToString() + "'";
}

std::string PathText(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return { reinterpret_cast<const char*>(text.data()), text.size() };
}

std::string QuotePath(const std::filesystem::path& path)
{
    return Quote(PathText(path));
}

bool HasControl(std::string_view text, bool allowLineBreaks) noexcept
{
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto byte = static_cast<std::uint8_t>(text[i]);
        if (byte < 0x20)
        {
            if (allowLineBreaks && (byte == '\t' || byte == '\n' || byte == '\r'))
            {
                continue;
            }
            return true;
        }
        if (byte == 0x7F)
        {
            return true;
        }
        // In valid UTF-8, C2 is always a lead byte; C2 80..C2 9F encode U+0080..U+009F.
        if (byte == 0xC2 && i + 1 < text.size() && static_cast<std::uint8_t>(text[i + 1]) <= 0x9F)
        {
            return true;
        }
    }
    return false;
}

} // namespace detail

} // namespace pash::core
