#include "CommandTest.h"

#include <algorithm>
#include <string>
#include <string_view>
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

// ---------- the form

namespace
{

// Keys, each as one read of the terminal.
constexpr std::string_view kDown = "\x1b[B";
constexpr std::string_view kAltUp = "\x1b[1;3A";
constexpr std::string_view kEnd = "\x1b[F";
constexpr std::string_view kCtrlC = "\x03";
constexpr std::string_view kCtrlD = "\x04";
constexpr std::string_view kCtrlU = "\x15";

void WithNote(core::Vault& v)
{
    FillVault(v);
    v.SetNote(P("/work/github"), "Recovery codes are in\nthe safe.");
}

} // namespace

TEST_CASE("edit ENTRY shows a form: the fields as cat shows them, then the note, then the keys")
{
    CommandFixture f(WithNote);
    f.Keys().recordScreens = true;
    f.Keys().Type("q");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    REQUIRE(f.Keys().screens.size() == 1);
    CHECK(f.Keys().screens[0] == "edit /work/github\n"
                                 "\xE2\x9D\xAF 0  user      tony\n"
                                 "  1  password  ******\n"
                                 "  2  notes     line one\n"
                                 "               line two\n"
                                 "\n"
                                 "  Recovery codes are in\n"
                                 "  the safe.\n"
                                 "j/k select  J/K move  e edit  a add  d delete  r rename\n"
                                 "s sensitive  g generate  v show  n note  q done  Ctrl-C discard");
    // Leaving without changes: only a line is left.
    CHECK(f.Keys().screen.Text() == "nothing changed in /work/github");
    CHECK(f.Keys().output.find("hunter2") == std::string::npos);
}

TEST_CASE("in the form, Alt+Up, Shift+Down, K and J move a field; saving keeps the new order")
{
    CommandFixture f(WithNote);
    f.Keys().recordScreens = true;
    // Select the password, move it up; select the notes, move them up twice; then save.
    f.Keys().Type("j").Type(kAltUp).Type(kEnd).Type("\x1b[A").Type("K").Type("K").Type("J").Type("\x1b[1;2A");
    f.Keys().Type("q").Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    CHECK(Names(f.OnDisk().GetEntry(P("/work/github"))) == Strings{ "notes", "password", "user" });
    CHECK(f.OnDisk().GetEntry(P("/work/github")).Note() == "Recovery codes are in\nthe safe.");
    CHECK(f.Keys().screen.Text() == "saved /work/github");

    // What the user saw after the first move: a mark on the moved field, and a header that says so.
    const std::string& moved = f.Keys().screens[2];
    CHECK(moved.starts_with("edit /work/github (not saved)\n\xE2\x9D\xAF 0* password  ******\n  1  user      tony\n"));
    // The save question, in place of the form.
    CHECK(f.Keys().screens.end()[-1].starts_with("Save the changes to /work/github?\n\xE2\x9D\xAF Save"));
}

TEST_CASE("in the form, Enter edits a value: in view from the old one, or hidden, once, if sensitive")
{
    CommandFixture f(WithNote);
    f.Keys().Type("\r").Type("ny\r");                               // user: "tony" + "ny"
    f.Keys().Type("j").Type("\r").Type("s3cret\r");                 // password: the form asks before saving anyway
    f.Keys().Type("j").Type("e").Type("\r3").Type(kCtrlD);          // notes, several lines
    f.Keys().Type(kEnd).Type("\r").Type("\rAsk Bob.").Type(kCtrlD); // the note
    f.Keys().Type("q").Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    const core::Entry& github = vault.GetEntry(P("/work/github"));
    CHECK(github.GetField("user").value == "tonyny");
    CHECK(github.GetField("password").value == "s3cret");
    CHECK(github.GetField("password").sensitive);
    CHECK(github.GetField("notes").value == "line one\nline two\n3");
    CHECK(github.Note() == "Recovery codes are in\nthe safe.\nAsk Bob.");
    // Neither the old password nor the new one was ever on the screen.
    CHECK(f.Keys().output.find("hunter2") == std::string::npos);
    CHECK(f.Keys().output.find("s3cret") == std::string::npos);
    // The prompts were asked in place of the form, and left nothing behind.
    CHECK(f.Keys().screen.Text() == "saved /work/github");
}

TEST_CASE("in the form, a adds, r renames, s marks, g generates and d deletes")
{
    CommandFixture f(FillVault);
    f.Keys().Type("a").Type("url\r").Type("https://github.com\r"); // after user: position 1
    f.Keys().Type("r").Type(kCtrlU).Type("link\r");
    f.Keys().Type("s");
    f.Keys().Type("j").Type("g");                    // the password, new
    f.Keys().Type("j").Type("d");                    // the notes, gone
    f.Keys().Type("a").Type("pin\r").Type("0000\r"); // sensitive by its name: hidden
    f.Keys().Type("q").Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);

    const core::Vault vault = f.OnDisk();
    const core::Entry& github = vault.GetEntry(P("/work/github"));
    CHECK(Names(github) == Strings{ "user", "link", "password", "pin" });
    CHECK(github.GetField("link").value == "https://github.com");
    CHECK(github.GetField("link").sensitive);
    CHECK(github.GetField("password").value.size() == 20);
    CHECK(github.GetField("password").value != "hunter2");
    CHECK(github.GetField("pin").value == "0000");
    CHECK(github.GetField("pin").sensitive);
    CHECK(f.Keys().output.find(github.GetField("password").value) == std::string::npos);
}

TEST_CASE("the form says what went wrong on its status line, and goes on")
{
    CommandFixture f(FillVault);
    f.Keys().recordScreens = true;
    f.Keys().Type("r").Type(kCtrlU).Type("password\r"); // taken
    f.Keys().Type("a").Type("7\r");                     // a number
    f.Keys().Type("j").Type("\r").Type("\r");           // a sensitive value: nothing typed
    f.Keys().Type("j").Type("v");                       // notes: not sensitive
    f.Keys().Type("q");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    const std::vector<std::string>& screens = f.Keys().screens;
    const auto shown = [&](std::string_view text) {
        return std::any_of(screens.begin(), screens.end(),
                           [&](const std::string& screen) { return screen.find(text) != std::string::npos; });
    };
    CHECK(shown("'password' is there already"));
    CHECK(shown("invalid field name '7': a number addresses a field by position"));
    CHECK(shown("nothing typed: the value stays"));
    CHECK(shown("'notes' is not sensitive: it is shown already"));
    CHECK(f.Keys().screen.Text() == "nothing changed in /work/github");
    CHECK(f.OnDisk().GetField(P("/work/github"), "password").value == "hunter2");
}

TEST_CASE("v shows a sensitive value apart from the form, until a key is pressed")
{
    CommandFixture f(FillVault);
    f.Keys().Type("j").Type("v").Type("x").Type("q");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    CHECK(f.Keys().output.find("hunter2") != std::string::npos); // shown, on the alternate screen
    CHECK(f.Keys().screen.Text() == "nothing changed in /work/github");
    CHECK_FALSE(f.Keys().screen.AltScreen());
}

TEST_CASE("leaving the form with changes asks: save, discard, or keep editing")
{
    CommandFixture f(FillVault);
    // Discard.
    f.Keys().Type("d").Type("q").Type(std::string(kDown)).Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    CHECK(f.Keys().screen.Text().ends_with("nothing saved to /work/github"));
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 3);

    // Keep editing, then save.
    f.Keys().Type("d").Type("q").Type(std::string(kDown)).Type(std::string(kDown)).Type("\r").Type("q").Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 2);

    // Ctrl-C asks before throwing changes away; Escape leaves like q.
    f.Keys().Type("d").Type(kCtrlC).Type("n").Type(kCtrlC).Type("y");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Interrupted);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 2);
    f.Keys().Type("\x1b");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);

    // A terminal that goes away discards the changes.
    f.Keys().Type("d");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Interrupted);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 2);
}

TEST_CASE("the form makes a missing entry, and only if it is saved")
{
    CommandFixture f(FillVault);
    f.Keys().recordScreens = true;
    f.Keys().Type("q");
    CHECK(f.Repl("edit /work/new") == sdk::ExitCode::Ok);
    CHECK_FALSE(f.OnDisk().Find(P("/work/new")));
    CHECK(f.Keys().screens[0] == "edit /work/new (new entry)\n"
                                 "  (no fields: a adds one)\n"
                                 "\n"
                                 "\xE2\x9D\xAF (no note: n writes one)\n"
                                 "j/k select  J/K move  e edit  a add  d delete  r rename\n"
                                 "s sensitive  g generate  v show  n note  q done  Ctrl-C discard");

    f.Keys().Type("a").Type("user\r").Type("me\r").Type("n").Type("hello").Type(kCtrlD).Type("q").Type("\r");
    CHECK(f.Repl("edit /work/new") == sdk::ExitCode::Ok);
    const core::Vault vault = f.OnDisk();
    CHECK(vault.GetField(P("/work/new"), "user").value == "me");
    CHECK(vault.GetEntry(P("/work/new")).Note() == "hello");

    CHECK(f.Repl("edit /nowhere/new") == sdk::ExitCode::Error); // its group must exist
    CHECK(f.Repl("edit /work") == sdk::ExitCode::Error);        // a group
}

TEST_CASE("after auto-lock minutes without a key, the form gives up, saves nothing, and the vault locks")
{
    CommandFixture f(FillVault);
    SessionImpl& session = f.shell.GetSession();
    f.Keys().Type("d").Timeout();
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Error);
    CHECK(f.Err().find("nothing was typed for 10 minutes, so nothing was saved") != std::string::npos);
    CHECK(f.Err().find("pash: locked after 10 minutes without input") != std::string::npos);
    CHECK_FALSE(session.IsUnlocked());
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 3);
    CHECK(f.Keys().screen.Text().empty());

    // Also while a question is open.
    f.ClearOutput();
    f.Keys().Type("a").Type("ur").Timeout();
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Error);
    CHECK_FALSE(session.IsUnlocked());

    // Without auto-lock, the form waits.
    CHECK(f.Run({ "config", "auto-lock", "0" }) == sdk::ExitCode::Ok);
    f.Keys().Type("d").Timeout().Type("q").Type("\r");
    CHECK(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    CHECK(f.OnDisk().GetEntry(P("/work/github")).FieldCount() == 2);
}

TEST_CASE("the form needs a terminal that can draw it")
{
    CommandFixture none(FillVault, { .terminal = false, .outIsTerminal = false, .columns = 80, .globalOptions = {} });
    CHECK(none.Run({ "edit", "/work/github" }) == sdk::ExitCode::NeedsInteraction);

    CommandFixture dumb(FillVault);
    dumb.Keys().vt = false;
    CHECK(dumb.Run({ "edit", "/work/github" }) == sdk::ExitCode::Error);
    CHECK(dumb.Err().find("this terminal cannot show the form") != std::string::npos);
    CHECK(dumb.Err().find("edit ENTRY FIELD VALUE") != std::string::npos);
}

TEST_CASE("edit highlights URLs in previews and keeps sensitive URLs masked")
{
    CommandFixture f([](core::Vault& v) {
        FillVault(v);
        v.SetField(P("/work/github"), "user", "https://example.org");
        v.SetField(P("/work/github"), "password", "https://hidden.example");
        v.SetNote(P("/work/github"), "More: http://notes.example.");
    });
    constexpr auto depth = console::ColorDepth::Basic;
    f.fake.console.SetColors(depth, depth, depth);
    f.Keys().Type("jjjq"); // Move from the URL through the mask and notes field to the note.
    REQUIRE(f.Repl("edit /work/github") == sdk::ExitCode::Ok);
    const auto link = console::Sgr(console::styles::Link, depth);
    const auto selected = console::Sgr(console::styles::Selected, depth);
    const auto sensitive = console::Sgr(console::styles::Sensitive, depth);
    CHECK(f.Keys().output.find(selected + "https://example.org") != std::string::npos);
    CHECK(f.Keys().output.find(sensitive + "******") != std::string::npos);
    CHECK(f.Keys().output.find(selected + "******") != std::string::npos);
    CHECK(f.Keys().output.find(selected + "http://notes.example") != std::string::npos);
    CHECK(f.Keys().output.find(link + "https://example.org") != std::string::npos);
    CHECK(f.Keys().output.find(link + "http://notes.example") != std::string::npos);
    CHECK(f.Keys().output.find("hidden.example") == std::string::npos);
}
