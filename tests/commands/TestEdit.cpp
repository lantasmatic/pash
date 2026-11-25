#include "CommandTest.h"

#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

namespace
{

std::vector<std::string> Names(const core::Entry& entry)
{
    std::vector<std::string> names;
    for (const core::Field& field : entry.Fields())
    {
        names.push_back(field.name);
    }
    return names;
}

using Strings = std::vector<std::string>;

} // namespace

TEST_CASE("edit ENTRY FIELD VALUE replaces a value, or adds the field at the end")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit", "/work/github", "user", "anthony" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "url", "https://github.com" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "mod", "/work/github", "1", "n3w" }) == sdk::ExitCode::Ok); // by position
    CHECK(f.Out().empty());

    const core::Vault vault = f.OnDisk();
    const core::Entry& github = vault.GetEntry(P("/work/github"));
    CHECK(Names(github) == Strings{ "user", "password", "notes", "url" });
    CHECK(github.GetField("user").value == "anthony");
    CHECK(github.GetField("password").value == "n3w");
    CHECK(github.GetField("password").sensitive);  // kept
    CHECK_FALSE(github.GetField("url").sensitive); // guessed
}

TEST_CASE("edit creates a missing entry, but not the groups above it")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit", "/work/new", "pin", "0000" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/new")).GetField("pin").sensitive); // guessed

    CHECK(f.Run({ "edit", "/nowhere/new", "user", "me" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("there is no group '/nowhere'") != std::string::npos);
    CHECK(f.Err().find("mkdir -p") != std::string::npos);
    CHECK(f.Run({ "edit", "/work", "user", "me" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("'/work' is a group") != std::string::npos);

    // A position names an existing field only, so it creates nothing.
    CHECK(f.Run({ "edit", "/work/other", "0", "x" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("no field '0' in '/work/other'") != std::string::npos);
    CHECK(f.Run({ "edit", "/work/github", "3", "x" }) == sdk::ExitCode::Error);
    // A value the vault refuses rolls the new entry back.
    CHECK(f.Run({ "edit", "/work/bad", "f", "esc\x1b" }) == sdk::ExitCode::Error);
    const core::Vault vault = f.OnDisk();
    CHECK_FALSE(vault.Find(P("/work/other")));
    CHECK_FALSE(vault.Find(P("/work/bad")));
    CHECK_FALSE(vault.Find(P("/nowhere")));
}

TEST_CASE("edit -s and -p mark a field; on an existing field without a value, that is all they do")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit", "/work/github", "url", "x", "-s" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "password", "-p" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "user", "--sensitive" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "user", "-s", "-p" }) == sdk::ExitCode::Usage);

    const core::Vault vault = f.OnDisk();
    const core::Entry& github = vault.GetEntry(P("/work/github"));
    CHECK(github.GetField("url").sensitive);
    CHECK_FALSE(github.GetField("password").sensitive);
    CHECK(github.GetField("password").value == "hunter2"); // unchanged
    CHECK(github.GetField("user").sensitive);
}

TEST_CASE("edit -d, -r and -m delete, rename and move a field")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit", "/work/github", "notes", "-m", "0" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "user", "--rename", "login" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "2", "-d" }) == sdk::ExitCode::Ok); // the password, now third
    CHECK(Names(f.OnDisk().GetEntry(P("/work/github"))) == Strings{ "notes", "login" });

    CHECK(f.Run({ "edit", "/work/github", "login", "-m", "2" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("position 2 is past the end: '/work/github' has 2 fields") != std::string::npos);
    CHECK(f.Run({ "edit", "/work/github", "login", "-r", "notes" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "edit", "/work/github", "login", "-r", "7" }) == sdk::ExitCode::Error); // a number
    CHECK(f.Run({ "edit", "/work/github", "gone", "-d" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "edit", "/work/missing", "x", "-d" }) == sdk::ExitCode::Error);

    // Each says what to do with the field, and nothing else.
    CHECK(f.Run({ "edit", "/work/github", "login", "x", "-d" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "edit", "/work/github", "login", "-d", "-m", "0" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "edit", "/work/github", "login", "-r", "a", "-s" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "edit", "/work/github", "login", "-m", "-1" }) == sdk::ExitCode::Usage);
    CHECK(Names(f.OnDisk().GetEntry(P("/work/github"))) == Strings{ "notes", "login" });
}

TEST_CASE("edit ENTRY FIELD asks for the value: in view from the old one, or hidden and twice if sensitive")
{
    CommandFixture f(FillVault);
    f.Keys().Type("ny\r"); // after "tony"
    CHECK(f.Run({ "edit", "/work/github", "user" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetField(P("/work/github"), "user").value == "tonyny");

    f.Keys().Type("s3cret\r").Type("s3cret\r");
    CHECK(f.Run({ "edit", "/work/github", "password" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetField(P("/work/github"), "password").value == "s3cret");
    CHECK(f.Keys().output.find("s3cret") == std::string::npos); // never shown
    CHECK(f.Keys().output.find("hunter2") == std::string::npos);

    // A new field is hidden when its name looks sensitive, or with -s.
    f.Keys().Type("1234\r").Type("1234\r");
    CHECK(f.Run({ "edit", "/work/github", "pin" }) == sdk::ExitCode::Ok);
    f.Keys().Type("abc\r").Type("abc\r");
    CHECK(f.Run({ "edit", "/work/github", "answer", "-s" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.GetField(P("/work/github"), "pin").value == "1234");
    CHECK(vault.GetField(P("/work/github"), "answer").sensitive);
    CHECK(f.Keys().output.find("1234") == std::string::npos);

    // Entries that differ: nothing changes.
    f.Keys().Type("one\r").Type("two\r").Type("one\r").Type("two\r").Type("one\r").Type("two\r");
    CHECK(f.Run({ "edit", "/work/github", "password" }) == sdk::ExitCode::Error);
    CHECK(f.OnDisk().GetField(P("/work/github"), "password").value == "s3cret");
}

TEST_CASE("edit asks for a value of several lines in the text area")
{
    CommandFixture f(FillVault);
    f.Keys().Type("\r3").Type("\x04"); // after "line one\nline two"
    CHECK(f.Run({ "edit", "/work/github", "notes" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetField(P("/work/github"), "notes").value == "line one\nline two\n3");
}

TEST_CASE("without a terminal, edit cannot ask, and says so")
{
    CommandFixture f(FillVault, { .terminal = false, .outIsTerminal = false, .columns = 80, .globalOptions = {} });
    CHECK(f.Run({ "edit", "/work/github", "user" }) == sdk::ExitCode::NeedsInteraction);
    CHECK(f.Run({ "edit", "/work/github", "pin", "-s" }) == sdk::ExitCode::NeedsInteraction);
    CHECK(f.Run({ "edit", "/work/github", "user", "me" }) == sdk::ExitCode::Ok); // nothing to ask
}

TEST_CASE("edit --stdin reads the value from the next line of standard input")
{
    CommandFixture f(FillVault);
    f.input.lines->push_back("from stdin");
    f.input.lines->push_back("second");
    CHECK(f.Run({ "edit", "/work/github", "password", "--stdin" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/github", "user", "--stdin" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.GetField(P("/work/github"), "password").value == "from stdin");
    CHECK(vault.GetField(P("/work/github"), "user").value == "second");

    CHECK(f.Run({ "edit", "/work/github", "user", "--stdin" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("standard input ended before the value") != std::string::npos);
    CHECK(f.Run({ "edit", "/work/github", "user", "x", "--stdin" }) == sdk::ExitCode::Usage);
}

TEST_CASE("edit -n sets the note: from the command line, standard input or the text area")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit", "/work/github", "-n", "Recovery codes are in the safe." }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).Note() == "Recovery codes are in the safe.");

    f.input.lines->push_back("line one");
    f.input.lines->push_back("");
    f.input.lines->push_back("line three");
    CHECK(f.Run({ "edit", "/work/github", "--note", "--stdin" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).Note() == "line one\n\nline three");

    f.Keys().Type("\rmore").Type("\x04");
    CHECK(f.Run({ "edit", "/work/github", "-n" }) == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).Note() == "line one\n\nline three\nmore");

    CHECK(f.Run({ "edit", "/work/github", "-n", "" }) == sdk::ExitCode::Ok); // removed
    CHECK(f.OnDisk().GetEntry(P("/work/github")).Note().empty());

    // A note on a missing entry creates it; no note creates nothing.
    CHECK(f.Run({ "edit", "/work/new", "-n", "hello" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "edit", "/work/none", "-n", "" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.GetEntry(P("/work/new")).Note() == "hello");
    CHECK_FALSE(vault.Find(P("/work/none")));

    CHECK(f.Run({ "edit", "/work/github", "-n", "text", "more" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "edit", "/work/github", "-n", "x", "-d" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "edit", "/work/github", "-n", "x", "-s" }) == sdk::ExitCode::Usage);
}

TEST_CASE("edit needs an entry, and in a nested shell takes its scope's")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "edit" }) == sdk::ExitCode::Usage);
    CHECK(f.Nested(P("/work/gitlab"), { "edit", "url", "https://gitlab.com" }) == sdk::ExitCode::Ok);
    CHECK(f.Nested(P("/work/gitlab"), { "edit", "-n", "a note" }) == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.GetField(P("/work/gitlab"), "url").value == "https://gitlab.com");
    CHECK(vault.GetEntry(P("/work/gitlab")).Note() == "a note");
}
