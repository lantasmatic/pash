#include "TempDir.h"

#include <pash/core/Error.h>
#include <pash/core/Files.h>
#include <pash/core/Legacy.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace pash;
using core::FormatError;
using core::VaultPath;
using core::legacy::ParsePlainXml;

namespace
{

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

// The format PassBashPro's `order 66` writes (ARCHITECTURE.md Appendix A).
constexpr std::string_view kDump = R"(<?xml version="1.0" encoding="UTF-8"?>
<Group name=".">
    <Group name="work">
        <Item name="github">
            <Entry key="Username" value="tony" weight="4"/>
            <Entry key="Password" value="s3cret" weight="8"/>
            <Entry key="Note" value="first &amp; foremost" weight="4"/>
        </Item>
        <Item name="empty"/>
        <Group name="nested">
            <Item name="mail"/>
        </Group>
    </Group>
    <Item name="bank">
        <Entry key="PIN" value="1234"/>
        <Entry key="Card" value="4111" weight="-1"/>
    </Item>
</Group>
)";

std::string ParseError(std::string_view xml)
{
    try
    {
        (void)ParsePlainXml(xml);
        return "";
    }
    catch (const FormatError& e)
    {
        return e.what();
    }
}

std::string Item(std::string_view entries)
{
    return "<Group name=\".\"><Item name=\"i\">" + std::string(entries) + "</Item></Group>";
}

} // namespace

TEST_CASE("a PassBashPro dump maps to groups, entries and ordered fields")
{
    const core::legacy::LegacyImport result = ParsePlainXml(kDump);
    const core::Vault& vault = result.vault;
    CHECK(result.notes.empty());

    const core::Entry& github = vault.GetEntry(P("/work/github"));
    REQUIRE(github.FieldCount() == 3);
    // Ordered by (weight, key): Note and Username share weight 4.
    CHECK(github.Fields()[0].name == "Note");
    CHECK(github.Fields()[0].value == "first & foremost");
    CHECK(github.Fields()[1].name == "Username");
    CHECK(github.Fields()[2].name == "Password");
    CHECK_FALSE(github.GetField("Username").sensitive);
    CHECK(github.GetField("Password").sensitive);

    CHECK(vault.GetEntry(P("/work/empty")).FieldCount() == 0);
    CHECK(vault.Find(P("/work/nested/mail")) != nullptr);

    const core::Entry& bank = vault.GetEntry(P("/bank"));
    REQUIRE(bank.FieldCount() == 2);
    CHECK(bank.Fields()[0].name == "Card"); // weight -1; a missing weight is 0
    CHECK(bank.Fields()[1].name == "PIN");
    CHECK(bank.GetField("PIN").sensitive);
    CHECK_FALSE(bank.GetField("Card").sensitive);
}

TEST_CASE("duplicate keys, which PassBashPro allowed, are renamed and reported")
{
    const auto result = ParsePlainXml(Item(R"xml(<Entry key="pw" value="a" weight="1"/>
                                              <Entry key="pw" value="b" weight="2"/>
                                              <Entry key="pw" value="c" weight="3"/>
                                              <Entry key="pw (2)" value="d" weight="4"/>)xml"));
    const core::Entry& entry = result.vault.GetEntry(P("/i"));
    REQUIRE(entry.FieldCount() == 4);
    CHECK(entry.GetField("pw").value == "a");
    CHECK(entry.GetField("pw (2)").value == "b");
    CHECK(entry.GetField("pw (3)").value == "c");
    CHECK(entry.GetField("pw (2) (2)").value == "d");
    REQUIRE(result.notes.size() == 3);
    CHECK(result.notes[0] == "renamed a second field 'pw' in '/i' to 'pw (2)'");
}

TEST_CASE("keys that are numbers, which now address fields by position, are renamed and reported")
{
    const auto result = ParsePlainXml(Item(R"xml(<Entry key="1" value="a" weight="1"/>
                                              <Entry key="#1" value="b" weight="2"/>
                                              <Entry key="2" value="c" weight="3"/>)xml"));
    const core::Entry& entry = result.vault.GetEntry(P("/i"));
    REQUIRE(entry.FieldCount() == 3);
    CHECK(entry.Fields()[0].name == "#1");
    CHECK(entry.Fields()[0].value == "a");
    CHECK(entry.Fields()[1].name == "#1 (2)");
    CHECK(entry.Fields()[2].name == "#2");
    REQUIRE(result.notes.size() == 3);
    CHECK(result.notes[0] == "renamed field '1' in '/i' to '#1': a number addresses a field by position");
    CHECK(result.notes[1] == "renamed a second field '#1' in '/i' to '#1 (2)'");
}

TEST_CASE("anything the mapping cannot represent is rejected with its path")
{
    CHECK(ParseError("<Group name=\".\">").find("not a PassBashPro dump: the XML is malformed") != std::string::npos);
    CHECK(ParseError("").find("not a PassBashPro dump") != std::string::npos);
    CHECK(ParseError("<Item name=\"x\"/>") == "not a PassBashPro dump: the root element must be <Group>");
    CHECK(
        ParseError("<Group name=\".\"><Item name=\"i\"><Group name=\"g\"/></Item></Group>") ==
        "line 1: '/i' holds a <Group>: PassBashPro allowed this by mistake; move it out in PassBashPro and dump again");
    CHECK(ParseError("<Group name=\".\"><Entry key=\"k\" value=\"v\"/></Group>") ==
          "line 1: a field outside an item, in '/'");
    CHECK(ParseError("<Group name=\".\"><Folder name=\"f\"/></Group>") == "line 1: unexpected element <Folder> in '/'");
    CHECK(ParseError(Item("<Note/>")) == "line 1: unexpected element <Note> in '/i'");
    CHECK(ParseError("<Group name=\".\"><Group/></Group>") == "line 1: <Group> without a name, in '/'");
    CHECK(ParseError(Item("<Entry value=\"v\"/>")) == "line 1: a field without a key, in '/i'");
    CHECK(ParseError(Item("<Entry key=\"k\" value=\"v\" weight=\"heavy\"/>")) ==
          "line 1: field 'k' in '/i' has a weight that is not a number");
    CHECK(ParseError("<Group name=\".\"><Group name=\"x\"/><Item name=\"x\"/></Group>") ==
          "line 1: duplicate name 'x' in '/'");
    CHECK(ParseError("<Group name=\".\"><Item name=\"a/b\"/></Group>") ==
          "line 1: invalid name 'a/b': it must not contain '/', in '/'");
    CHECK(ParseError(Item("<Entry key=\"\" value=\"v\"/>")).find("a field name must not be empty") !=
          std::string::npos);
    // Text from a non-UTF-8 console code page ("测试" in GBK).
    CHECK(ParseError(Item("<Entry key=\"k\" value=\"\xB2\xE2\xCA\xD4\"/>")) ==
          "line 1: field 'k' in '/i': the value is not valid UTF-8");
    CHECK(ParseError("<Group name=\".\">\n\n  <Folder/>\n</Group>") == "line 3: unexpected element <Folder> in '/'");
}

TEST_CASE("a dump is read from a file")
{
    const tests::TempDir dir;
    const auto file = dir / "tony.xml";
    core::WriteFileAtomically(file, tests::Bytes(kDump));
    CHECK(core::legacy::LoadPlainXml(file).vault.Find(P("/work/github")) != nullptr);
    CHECK_THROWS_AS((void)core::legacy::LoadPlainXml(dir / "missing.xml"), core::NotFound);
}
