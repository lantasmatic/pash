#include <pash/core/Codec.h>
#include <pash/core/Error.h>
#include <pash/core/Names.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace pash;
using core::DecodeXml;
using core::EncodeXml;
using core::FormatError;
using core::Vault;
using core::VaultPath;

namespace
{

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

std::string Encode(const Vault& vault)
{
    return std::string(EncodeXml(vault).View());
}

/**
 * @brief The message DecodeXml() throws for the text, or "" if it succeeds.
 */
std::string DecodeError(std::string_view text)
{
    try
    {
        (void)DecodeXml(text);
        return "";
    }
    catch (const FormatError& e)
    {
        return e.what();
    }
}

std::string Doc(std::string_view body)
{
    return "<pash version=\"1\">" + std::string(body) + "</pash>";
}

} // namespace

TEST_CASE("the encoding is deterministic and matches the documented format")
{
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    vault.SetField(P("/work/github"), "username", "tony");
    vault.SetField(P("/work/github"), "password", "s3cret");
    vault.CreateGroup(P("/empty"));
    vault.CreateEntry(P("/note"));

    const std::string expected = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                 "<pash version=\"1\">\n"
                                 "  <group name=\"empty\"/>\n"
                                 "  <group name=\"work\">\n"
                                 "    <entry name=\"github\">\n"
                                 "      <field name=\"username\" value=\"tony\"/>\n"
                                 "      <field name=\"password\" value=\"s3cret\" sensitive=\"true\"/>\n"
                                 "    </entry>\n"
                                 "  </group>\n"
                                 "  <entry name=\"note\"/>\n"
                                 "</pash>\n";
    CHECK(Encode(vault) == expected);
    CHECK(Encode(DecodeXml(expected)) == expected);
    CHECK(Encode(Vault()) == "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<pash version=\"1\"/>\n");
    CHECK(DecodeXml(Encode(Vault())).Root().Empty());
}

TEST_CASE("a note comes after the fields, and only when there is one")
{
    Vault vault;
    vault.CreateEntry(P("/both"));
    vault.SetField(P("/both"), "user", "tony");
    vault.SetNote(P("/both"), "Recovery codes:\n\t1234 & <5678>\r\n");
    vault.CreateEntry(P("/only"));
    vault.SetNote(P("/only"), "just a note");

    const std::string expected = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                 "<pash version=\"1\">\n"
                                 "  <entry name=\"both\">\n"
                                 "    <field name=\"user\" value=\"tony\"/>\n"
                                 "    <note value=\"Recovery codes:&#10;&#9;1234 &amp; &lt;5678&gt;&#13;&#10;\"/>\n"
                                 "  </entry>\n"
                                 "  <entry name=\"only\">\n"
                                 "    <note value=\"just a note\"/>\n"
                                 "  </entry>\n"
                                 "</pash>\n";
    CHECK(Encode(vault) == expected);
    const Vault decoded = DecodeXml(expected);
    CHECK(decoded.GetEntry(P("/both")).Note() == "Recovery codes:\n\t1234 & <5678>\r\n");
    CHECK(decoded.GetEntry(P("/only")).Note() == "just a note");
    CHECK(decoded.GetEntry(P("/only")).FieldCount() == 0);
    CHECK(Encode(decoded) == expected);

    // An empty note is no note, and is not written back.
    const Vault empty = DecodeXml(Doc("<entry name=\"e\"><note value=\"\"></note></entry>"));
    CHECK(empty.GetEntry(P("/e")).Note().empty());
    CHECK(Encode(empty).find("<note") == std::string::npos);
}

TEST_CASE("every value the model accepts survives a round trip")
{
    const std::vector<std::string> values = {
        "",
        "plain",
        "&<>\"' all of them",
        "tab\there",
        "line\nbreak",
        "cr\rlf\r\nboth",
        "  leading and trailing  ",
        "\xE4\xB8\xAD\xE6\x96\x87 caf\xC3\xA9 \xF0\x9F\x94\x91",
        "&amp; already escaped",
    };
    Vault vault;
    const VaultPath entry = VaultPath().Child("a&b<c>\"d'").Child("\xE4\xB8\xAD");
    vault.CreateEntry(entry);
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        vault.SetField(entry, "f" + std::to_string(i) + " & <x>", values[i], i % 2 == 0);
    }

    const std::string text = Encode(vault);
    CHECK(text.find("value=\"tab&#9;here\"") != std::string::npos);
    CHECK(text.find("value=\"cr&#13;lf&#13;&#10;both\"") != std::string::npos);
    CHECK(text.find("name=\"a&amp;b&lt;c&gt;&quot;d'\"") != std::string::npos);

    const Vault decoded = DecodeXml(text);
    const core::Entry& copy = decoded.GetEntry(entry);
    REQUIRE(copy.FieldCount() == values.size());
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        CAPTURE(i);
        CHECK(copy.Fields()[i].name == "f" + std::to_string(i) + " & <x>");
        CHECK(copy.Fields()[i].value == values[i]);
        CHECK(copy.Fields()[i].sensitive == (i % 2 == 0));
    }
    CHECK(Encode(decoded) == text);
}

TEST_CASE("hand-written documents may use the rest of the accepted syntax")
{
    const std::string text = "\xEF\xBB\xBF<?xml version='1.0' encoding='utf-8' standalone='yes'?>\n"
                             "<!-- exported by hand -->\n"
                             "<pash version='1'>\n"
                             "  <!-- a comment between elements -->\n"
                             "  <group  name = \"g\" >\n"
                             "    <entry name='e'>\n"
                             "      <field name=\"refs\" value=\"&#x41;&#66;&apos;&quot;&lt;&gt;&amp;\"></field>\n"
                             "      <field name=\"spaced\" value=\"a\n"
                             "b\tc\r\nd\"/>\n"
                             "      <field name=\"plain\" value=\"x\" sensitive=\"false\"/>\n"
                             "    </entry>\n"
                             "  </group>\n"
                             "</pash>\n"
                             "<!-- trailing comment -->\n";
    const Vault vault = DecodeXml(text);
    const VaultPath e = P("/g/e");
    CHECK(vault.GetField(e, "refs").value == "AB'\"<>&");
    CHECK(vault.GetField(e, "spaced").value == "a b c d"); // literal line breaks and tabs become spaces
    CHECK_FALSE(vault.GetField(e, "plain").sensitive);
    CHECK(DecodeXml("<pash version=\"1\"></pash>").Root().Empty());
}

TEST_CASE("the reader rejects everything outside the format, with a line number")
{
    using Case = std::pair<std::string, std::string>;
    const std::vector<Case> cases = {
        { "", "line 1: expected the <pash> element" },
        { "  \n  ", "line 2: expected the <pash> element" },
        { "hello", "line 1: expected the <pash> element" },
        { "<other/>", "line 1: the root element must be <pash>, not <other>" },
        { "<pash/>", "line 1: <pash> needs a version attribute" },
        { "<pash version=\"2\"/>", "line 1: unsupported pash XML version '2'" },
        { "<pash version=\"1\" extra=\"x\"/>", "line 1: unknown attribute 'extra' on <pash>" },
        { "<!DOCTYPE pash><pash version=\"1\"/>", "line 1: DOCTYPE and CDATA sections are not supported" },
        { Doc("<![CDATA[x]]>"), "line 1: DOCTYPE and CDATA sections are not supported" },
        { Doc("<?pi x?>"), "line 1: processing instructions are not supported" },
        { Doc("hello"), "line 1: unexpected text: only elements and comments are allowed here" },
        { Doc("<item name=\"x\"/>"), "line 1: unexpected <item> in <pash>" },
        { Doc("<field name=\"a\" value=\"b\"/>"), "line 1: unexpected <field> in <pash>" },
        { Doc("<group name=\"x\" color=\"red\"/>"), "line 1: unknown attribute 'color' on <group>" },
        { Doc("<group name=\"x\" name=\"y\"/>"), "line 1: duplicate attribute 'name' on <group>" },
        { Doc("<group/>"), "line 1: <group> needs a name attribute" },
        { Doc("<group name=\"x\"/><entry name=\"x\"/>"), "line 1: duplicate name 'x' in '/'" },
        { Doc("<group name=\"a/b\"/>"), "line 1: invalid name 'a/b': it must not contain '/'" },
        { Doc("<group name=\"\"/>"), "line 1: a name must not be empty" },
        { Doc("<entry name=\"e\"><group name=\"g\"/></entry>"), "line 1: unexpected <group> in <entry>" },
        { Doc("<entry name=\"e\"><field value=\"v\"/></entry>"), "line 1: <field> needs a name attribute" },
        { Doc("<entry name=\"e\"><field name=\"a\"/><field name=\"a\"/></entry>"),
          "line 1: duplicate field 'a' in '/e'" },
        { Doc("<entry name=\"e\"><field name=\"1\" value=\"v\"/></entry>"),
          "line 1: invalid field name '1': a number addresses a field by position" },
        { Doc("<entry name=\"e\"><note/></entry>"), "line 1: <note> needs a value attribute" },
        { Doc("<entry name=\"e\"><note value=\"a\" sensitive=\"true\"/></entry>"),
          "line 1: unknown attribute 'sensitive' on <note>" },
        { Doc("<entry name=\"e\"><note value=\"a\"/><note value=\"b\"/></entry>"),
          "line 1: an entry has at most one <note>" },
        { Doc("<entry name=\"e\"><note value=\"a\"/><field name=\"f\"/></entry>"),
          "line 1: <field> after <note>: the note comes last" },
        { Doc("<entry name=\"e\"><note value=\"a\"><field name=\"f\"/></note></entry>"),
          "line 1: <note> cannot contain elements" },
        { Doc("<entry name=\"e\"><note value=\"\x01\"/></entry>"),
          "line 1: the value contains a control character other than tab or a line break" },
        { Doc("<group name=\"g\"><note value=\"a\"/></group>"), "line 1: unexpected <note> in <group>" },
        { Doc("<entry name=\"e\"><field name=\"f\" sensitive=\"yes\"/></entry>"),
          "line 1: sensitive must be \"true\" or \"false\"" },
        { Doc("<entry name=\"e\"><field name=\"f\"><field name=\"g\"/></field></entry>"),
          "line 1: <field> cannot contain elements" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&#1;\"/></entry>"),
          "line 1: character reference '&#1;' is not an allowed character" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&#0;\"/></entry>"),
          "line 1: character reference '&#0;' is not an allowed character" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&#xD800;\"/></entry>"),
          "line 1: character reference '&#xD800;' is not an allowed character" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&#x110000;\"/></entry>"),
          "line 1: character reference '&#x110000;' is not an allowed character" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&#xZZ;\"/></entry>"),
          "line 1: malformed character reference '&#xZZ;'" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"&bogus;\"/></entry>"), "line 1: unknown entity '&bogus;'" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"a & b\"/></entry>"),
          "line 1: malformed reference: '&' must be escaped as &amp;" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"a<b\"/></entry>"),
          "line 1: '<' must be escaped in an attribute value" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"\x01\"/></entry>"),
          "line 1: the value contains a control character other than tab or a line break" },
        { Doc("<entry name=\"e\"><field name=\"f\" value=\"\xFF\"/></entry>"), "line 1: the value is not valid UTF-8" },
        { Doc("<group name=\"x\"></entry>"), "line 1: expected </group>, found </entry>" },
        { "<pash version=\"1\"><group name=\"x\">", "line 1: the document ends before <group> is closed" },
        { "<pash version=\"1\"><group name=\"x", "line 1: the document ends inside an attribute value" },
        { "<pash version=\"1\"><group ", "line 1: the document ends inside <group>" },
        { "<pash version=\"1\"><group name", "line 1: expected '=' after attribute 'name'" },
        { "<pash version=\"1\"/><pash version=\"1\"/>", "line 1: unexpected content after </pash>" },
        { "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><pash version=\"1\"/>",
          "line 1: unsupported encoding 'ISO-8859-1': only UTF-8 is supported" },
        { "<!-- unterminated <pash version=\"1\"/>", "line 1: unterminated comment" },
        { "<pash version=\"1\">\n<group name=\"a\">\n  <bogus/>\n</group></pash>",
          "line 3: unexpected <bogus> in <group>" },
    };
    for (const auto& [text, message] : cases)
    {
        CAPTURE(text);
        CHECK(DecodeError(text) == message);
    }
}

TEST_CASE("the reader enforces the nesting limit")
{
    std::string deep = "<pash version=\"1\">";
    for (std::size_t i = 0; i <= core::kMaxDepth; ++i)
    {
        deep += "<group name=\"g\">";
    }
    CHECK(DecodeError(deep).find("levels are allowed") != std::string::npos);
}

TEST_CASE("damaged documents fail cleanly")
{
    // A smoke test for the hand-written reader (run under AddressSanitizer in CI): random byte changes to a valid
    // document either decode to something that re-encodes stably, or throw FormatError. Nothing else.
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    vault.SetField(P("/work/github"), "user", "tony & <co>");
    vault.SetField(P("/work/github"), "password", "a\tb\nc");
    vault.CreateGroup(P("/empty"));
    const std::string original = Encode(vault);

    std::mt19937 random(20261123);
    std::uniform_int_distribution<int> byte(0, 255);
    std::uniform_int_distribution<int> edits(1, 4);
    for (int round = 0; round < 3000; ++round)
    {
        std::string text = original;
        for (int edit = edits(random); edit > 0 && !text.empty(); --edit)
        {
            const std::size_t at = std::uniform_int_distribution<std::size_t>(0, text.size() - 1)(random);
            switch (random() % 3)
            {
            case 0:
                text[at] = static_cast<char>(byte(random));
                break;
            case 1:
                text.erase(at, 1);
                break;
            default:
                text.insert(at, 1, static_cast<char>(byte(random)));
                break;
            }
        }
        CAPTURE(text);
        try
        {
            const std::string again = Encode(DecodeXml(text));
            CHECK(Encode(DecodeXml(again)) == again);
        }
        catch (const FormatError&)
        {
        }
    }
}
