// A strict reader for pash's plain XML (Codec.h). It handles exactly the subset EncodeXml() writes plus what a careful
// hand edit adds (comments, either quote style, references), and rejects everything else. It is not recursive: the
// open elements are kept on an explicit stack.

#include "pash/core/Codec.h"

#include "pash/core/Error.h"
#include "pash/core/Names.h"

#include "Text.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace pash::core
{

namespace
{

using detail::Quote;

/**
 * @brief An attribute; its value may be a secret, so it is wiped when it goes away.
 */
struct Attribute
{
    std::string_view name;
    std::string value;

    Attribute(std::string_view name, std::string value) noexcept : name(name), value(std::move(value))
    {
    }

    Attribute(Attribute&&) noexcept = default;
    Attribute& operator=(Attribute&&) noexcept = default;
    Attribute(const Attribute&) = delete;
    Attribute& operator=(const Attribute&) = delete;

    ~Attribute()
    {
        detail::WipeString(value);
    }
};

struct Tag
{
    std::string_view name;
    std::vector<Attribute> attributes;
    bool selfClosing = false;
    std::size_t line = 0;

    Attribute* Find(std::string_view attribute) noexcept
    {
        const auto found = std::find_if(attributes.begin(), attributes.end(),
                                        [attribute](const Attribute& a) { return a.name == attribute; });
        return found == attributes.end() ? nullptr : &*found;
    }
};

enum class Element : std::uint8_t
{
    Pash,
    Group,
    Entry,
    Field,
    Note,
};

struct Frame
{
    Element element;
    std::string_view tagName;
    VaultPath path;
    bool noteSeen = false; // for an entry: its note came, so nothing may follow
};

bool IsSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool EndsName(char c) noexcept
{
    return IsSpace(c) || c == '=' || c == '/' || c == '>' || c == '<' || c == '"' || c == '\'';
}

bool IsXmlChar(std::uint32_t c) noexcept
{
    return c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD) ||
           (c >= 0x10000 && c <= 0x10FFFF);
}

void AppendUtf8(std::string& out, std::uint32_t c)
{
    if (c < 0x80)
    {
        out += static_cast<char>(c);
    }
    else if (c < 0x800)
    {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

class Reader
{
public:
    explicit Reader(std::string_view text) noexcept : _text(text)
    {
    }

    Vault Read()
    {
        static constexpr std::string_view kBom = "\xEF\xBB\xBF";
        if (StartsWith(kBom))
        {
            Advance(kBom.size());
        }
        if (StartsWith("<?xml") && _pos + 5 < _text.size() && (IsSpace(_text[_pos + 5]) || _text[_pos + 5] == '?'))
        {
            ReadDeclaration();
        }
        SkipMisc();
        if (AtEnd() || Peek() != '<')
        {
            Fail("expected the <pash> element");
        }

        Tag root = ReadStartTag();
        if (root.name != "pash")
        {
            Fail("the root element must be <pash>, not <" + Printable(root.name) + ">", root.line);
        }
        CheckAttributes(root, { "version" });
        const Attribute* version = root.Find("version");
        if (!version)
        {
            Fail("<pash> needs a version attribute", root.line);
        }
        if (version->value != "1")
        {
            Fail("unsupported pash XML version " + Quote(version->value), root.line);
        }

        Vault vault;
        if (!root.selfClosing)
        {
            ReadContent(vault);
        }

        SkipMisc();
        if (!AtEnd())
        {
            Fail("unexpected content after </pash>");
        }
        return vault;
    }

private:
    // ---- the tree --------------------------------------------------------------------------------------------------

    void ReadContent(Vault& vault)
    {
        std::vector<Frame> open{ { Element::Pash, "pash", VaultPath() } };
        while (!open.empty())
        {
            SkipMisc();
            if (AtEnd())
            {
                Fail("the document ends before <" + std::string(open.back().tagName) + "> is closed");
            }
            if (Peek() != '<')
            {
                Fail("unexpected text: only elements and comments are allowed here");
            }
            if (StartsWith("</"))
            {
                ReadEndTag(open.back().tagName);
                open.pop_back();
                continue;
            }

            Tag tag = ReadStartTag();
            const Frame& parent = open.back();
            switch (parent.element)
            {
            case Element::Pash:
            case Element::Group:
                if (tag.name == "group" || tag.name == "entry")
                {
                    const bool isGroup = tag.name == "group";
                    VaultPath path = CreateNode(vault, tag, parent.path, isGroup);
                    if (!tag.selfClosing)
                    {
                        open.push_back({ isGroup ? Element::Group : Element::Entry, tag.name, std::move(path) });
                    }
                    break;
                }
                Fail("unexpected <" + Printable(tag.name) + "> in <" + std::string(parent.tagName) + ">", tag.line);
            case Element::Entry:
                if (tag.name == "field")
                {
                    if (parent.noteSeen)
                    {
                        Fail("<field> after <note>: the note comes last", tag.line);
                    }
                    ReadField(vault, tag, parent.path);
                    if (!tag.selfClosing)
                    {
                        open.push_back({ Element::Field, "field", parent.path });
                    }
                    break;
                }
                if (tag.name == "note")
                {
                    if (parent.noteSeen)
                    {
                        Fail("an entry has at most one <note>", tag.line);
                    }
                    open.back().noteSeen = true;
                    ReadNote(vault, tag, parent.path);
                    if (!tag.selfClosing)
                    {
                        open.push_back({ Element::Note, "note", parent.path });
                    }
                    break;
                }
                Fail("unexpected <" + Printable(tag.name) + "> in <entry>", tag.line);
            case Element::Field:
                Fail("<field> cannot contain elements", tag.line);
            case Element::Note:
                Fail("<note> cannot contain elements", tag.line);
            }
        }
    }

    VaultPath CreateNode(Vault& vault, Tag& tag, const VaultPath& parent, bool isGroup)
    {
        CheckAttributes(tag, { "name" });
        const Attribute* name = tag.Find("name");
        if (!name)
        {
            Fail("<" + std::string(tag.name) + "> needs a name attribute", tag.line);
        }
        try
        {
            VaultPath path = parent.Child(name->value);
            if (isGroup)
            {
                vault.CreateGroup(path, false);
            }
            else
            {
                vault.CreateEntry(path, false);
            }
            return path;
        }
        catch (const AlreadyExists&)
        {
            Fail("duplicate name " + Quote(name->value) + " in " + Quote(parent), tag.line);
        }
        catch (const Error& e)
        {
            Fail(e.what(), tag.line);
        }
    }

    void ReadField(Vault& vault, Tag& tag, const VaultPath& entry)
    {
        CheckAttributes(tag, { "name", "value", "sensitive" });
        Attribute* name = tag.Find("name");
        if (!name)
        {
            Fail("<field> needs a name attribute", tag.line);
        }
        Attribute* value = tag.Find("value");
        bool sensitive = false;
        if (const Attribute* flag = tag.Find("sensitive"))
        {
            if (flag->value != "true" && flag->value != "false")
            {
                Fail("sensitive must be \"true\" or \"false\"", tag.line);
            }
            sensitive = flag->value == "true";
        }
        try
        {
            // Validate first: a number would otherwise address an existing field.
            ValidateFieldName(name->value);
            if (vault.GetEntry(entry).FindField(name->value))
            {
                Fail("duplicate field " + Quote(name->value) + " in " + Quote(entry), tag.line);
            }
            vault.SetField(entry, name->value, value ? std::move(value->value) : std::string(), sensitive);
        }
        catch (const FormatError&)
        {
            throw;
        }
        catch (const Error& e)
        {
            Fail(e.what(), tag.line);
        }
    }

    void ReadNote(Vault& vault, Tag& tag, const VaultPath& entry)
    {
        CheckAttributes(tag, { "value" });
        Attribute* value = tag.Find("value");
        if (!value)
        {
            Fail("<note> needs a value attribute", tag.line);
        }
        try
        {
            vault.SetNote(entry, std::move(value->value));
        }
        catch (const Error& e)
        {
            Fail(e.what(), tag.line);
        }
    }

    void CheckAttributes(const Tag& tag, std::initializer_list<std::string_view> allowed)
    {
        for (const Attribute& attribute : tag.attributes)
        {
            if (std::find(allowed.begin(), allowed.end(), attribute.name) == allowed.end())
            {
                Fail("unknown attribute " + Quote(attribute.name) + " on <" + std::string(tag.name) + ">", tag.line);
            }
        }
    }

    // ---- tags ------------------------------------------------------------------------------------------------------

    Tag ReadStartTag()
    {
        // At '<'.
        if (StartsWith("<!"))
        {
            Fail("DOCTYPE and CDATA sections are not supported");
        }
        if (StartsWith("<?"))
        {
            Fail("processing instructions are not supported");
        }
        Tag tag;
        tag.line = _line;
        Advance(1);
        tag.name = ReadName();
        if (tag.name.empty())
        {
            Fail("expected an element name after '<'");
        }
        while (true)
        {
            const bool spaced = SkipWhitespace();
            if (AtEnd())
            {
                Fail("the document ends inside <" + Printable(tag.name) + ">", tag.line);
            }
            if (StartsWith("/>"))
            {
                Advance(2);
                tag.selfClosing = true;
                return tag;
            }
            if (Peek() == '>')
            {
                Advance(1);
                return tag;
            }
            const std::string_view name = ReadName();
            if (!spaced || name.empty())
            {
                Fail("malformed tag <" + Printable(tag.name) + ">");
            }
            SkipWhitespace();
            Expect('=', "expected '=' after attribute " + Quote(name));
            SkipWhitespace();
            if (AtEnd() || (Peek() != '"' && Peek() != '\''))
            {
                Fail("expected a quoted value for attribute " + Quote(name));
            }
            const char quote = Peek();
            Advance(1);
            std::string value = ReadAttributeValue(quote);
            if (tag.Find(name))
            {
                detail::WipeString(value);
                Fail("duplicate attribute " + Quote(name) + " on <" + Printable(tag.name) + ">", tag.line);
            }
            tag.attributes.emplace_back(name, std::move(value));
        }
    }

    void ReadEndTag(std::string_view expected)
    {
        Advance(2);
        const std::string_view name = ReadName();
        if (name != expected)
        {
            Fail("expected </" + std::string(expected) + ">, found </" + Printable(name) + ">");
        }
        SkipWhitespace();
        Expect('>', "malformed end tag </" + std::string(expected) + ">");
    }

    std::string_view ReadName()
    {
        const std::size_t start = _pos;
        while (!AtEnd() && !EndsName(Peek()))
        {
            Advance(1);
        }
        return _text.substr(start, _pos - start);
    }

    std::string ReadAttributeValue(char quote)
    {
        std::string value;
        detail::StringWiper wipeOnError(value);
        while (true)
        {
            if (AtEnd())
            {
                Fail("the document ends inside an attribute value");
            }
            const char c = Peek();
            if (c == quote)
            {
                Advance(1);
                break;
            }
            if (c == '<')
            {
                Fail("'<' must be escaped in an attribute value");
            }
            if (c == '&')
            {
                ReadReference(value);
            }
            else if (c == '\r')
            {
                // XML: a line break (CR LF, or CR alone) is normalised to LF, and whitespace in attributes to a space.
                value += ' ';
                Advance(1);
                if (!AtEnd() && Peek() == '\n')
                {
                    Advance(1);
                }
            }
            else if (c == '\n' || c == '\t')
            {
                value += ' ';
                Advance(1);
            }
            else
            {
                const std::size_t start = _pos;
                while (!AtEnd() && Peek() != quote && Peek() != '<' && Peek() != '&' && Peek() != '\r' &&
                       Peek() != '\n' && Peek() != '\t')
                {
                    Advance(1);
                }
                value.append(_text.substr(start, _pos - start));
            }
        }
        std::string result = std::move(value);
        return result;
    }

    void ReadReference(std::string& out)
    {
        // At '&'. The longest reference is "&#x10FFFF;" or "&#1114111;".
        const std::size_t end = _text.find(';', _pos);
        if (end == std::string_view::npos || end - _pos > 10)
        {
            Fail("malformed reference: '&' must be escaped as &amp;");
        }
        const std::string_view reference = _text.substr(_pos + 1, end - _pos - 1);
        static constexpr std::pair<std::string_view, char> kEntities[] = {
            { "lt", '<' }, { "gt", '>' }, { "amp", '&' }, { "quot", '"' }, { "apos", '\'' },
        };
        for (const auto& [name, character] : kEntities)
        {
            if (reference == name)
            {
                out += character;
                Advance(end - _pos + 1);
                return;
            }
        }

        if (reference.size() < 2 || reference.front() != '#')
        {
            Fail("unknown entity '&" + Printable(reference) + ";'");
        }
        const bool hex = reference[1] == 'x';
        const std::string_view digits = reference.substr(hex ? 2 : 1);
        if (digits.empty())
        {
            Fail("malformed character reference '&" + Printable(reference) + ";'");
        }
        std::uint32_t code = 0;
        for (const char digit : digits)
        {
            std::uint32_t value = 0;
            if (digit >= '0' && digit <= '9')
            {
                value = static_cast<std::uint32_t>(digit - '0');
            }
            else if (hex && digit >= 'a' && digit <= 'f')
            {
                value = static_cast<std::uint32_t>(digit - 'a' + 10);
            }
            else if (hex && digit >= 'A' && digit <= 'F')
            {
                value = static_cast<std::uint32_t>(digit - 'A' + 10);
            }
            else
            {
                Fail("malformed character reference '&" + Printable(reference) + ";'");
            }
            code = code * (hex ? 16 : 10) + value;
            if (code > 0x10FFFF)
            {
                break;
            }
        }
        if (!IsXmlChar(code))
        {
            Fail("character reference '&" + Printable(reference) + ";' is not an allowed character");
        }
        AppendUtf8(out, code);
        Advance(end - _pos + 1);
    }

    void ReadDeclaration()
    {
        const std::size_t end = _text.find("?>", _pos);
        if (end == std::string_view::npos)
        {
            Fail("unterminated XML declaration");
        }
        const std::string_view declaration = _text.substr(_pos, end - _pos);
        const std::size_t encoding = declaration.find("encoding");
        if (encoding != std::string_view::npos)
        {
            std::string_view rest = declaration.substr(encoding + 8);
            const auto trim = [&rest] {
                while (!rest.empty() && IsSpace(rest.front()))
                {
                    rest.remove_prefix(1);
                }
            };
            trim();
            if (!rest.empty() && rest.front() == '=')
            {
                rest.remove_prefix(1);
            }
            trim();
            if (!rest.empty() && (rest.front() == '"' || rest.front() == '\''))
            {
                const char quote = rest.front();
                rest.remove_prefix(1);
                rest = rest.substr(0, rest.find(quote));
            }
            const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
            std::string name;
            std::transform(rest.begin(), rest.end(), std::back_inserter(name), lower);
            if (name != "utf-8" && name != "utf8")
            {
                Fail("unsupported encoding " + Quote(rest) + ": only UTF-8 is supported");
            }
        }
        Advance(end + 2 - _pos);
    }

    // ---- low level -------------------------------------------------------------------------------------------------

    /**
     * @brief Skip whitespace and comments.
     */
    void SkipMisc()
    {
        while (true)
        {
            SkipWhitespace();
            if (!StartsWith("<!--"))
            {
                return;
            }
            const std::size_t end = _text.find("-->", _pos + 4);
            if (end == std::string_view::npos)
            {
                Fail("unterminated comment");
            }
            Advance(end + 3 - _pos);
        }
    }

    bool SkipWhitespace()
    {
        const std::size_t start = _pos;
        while (!AtEnd() && IsSpace(Peek()))
        {
            Advance(1);
        }
        return _pos != start;
    }

    void Expect(char c, const std::string& message)
    {
        if (AtEnd() || Peek() != c)
        {
            Fail(message);
        }
        Advance(1);
    }

    bool AtEnd() const noexcept
    {
        return _pos >= _text.size();
    }

    char Peek() const noexcept
    {
        return _text[_pos];
    }

    bool StartsWith(std::string_view prefix) const noexcept
    {
        return _text.substr(_pos).starts_with(prefix);
    }

    void Advance(std::size_t count) noexcept
    {
        const std::size_t end = std::min(_pos + count, _text.size());
        _line += static_cast<std::size_t>(std::count(_text.begin() + static_cast<std::ptrdiff_t>(_pos),
                                                     _text.begin() + static_cast<std::ptrdiff_t>(end), '\n'));
        _pos = end;
    }

    /**
     * @brief Element and attribute names for messages, with anything odd escaped.
     */
    static std::string Printable(std::string_view name)
    {
        std::string quoted = Quote(name);
        return quoted.substr(1, quoted.size() - 2);
    }

    [[noreturn]] void Fail(const std::string& message) const
    {
        throw FormatError(message, _line);
    }

    [[noreturn]] void Fail(const std::string& message, std::size_t line) const
    {
        throw FormatError(message, line);
    }

    std::string_view _text;
    std::size_t _pos = 0;
    std::size_t _line = 1;
};

} // namespace

Vault DecodeXml(std::string_view text)
{
    return Reader(text).Read();
}

} // namespace pash::core
