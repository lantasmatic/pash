#include "FakeTerminal.h"

#include <pash/console/LineEditor.h>
#include <pash/console/Secret.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace pash::console;
using pash::console::test::FakeTerminal;
using pash::console::test::StringSecret;

namespace
{

// Bytes of keys, as xterm sends them.
constexpr std::string_view kLeft = "\x1b[D";
constexpr std::string_view kRight = "\x1b[C";
constexpr std::string_view kUp = "\x1b[A";
constexpr std::string_view kDown = "\x1b[B";
constexpr std::string_view kHome = "\x1b[H";
constexpr std::string_view kEnd = "\x1b[F";
constexpr std::string_view kDelete = "\x1b[3~";
constexpr std::string_view kCtrlLeft = "\x1b[1;5D";
constexpr std::string_view kCtrlRight = "\x1b[1;5C";
constexpr std::string_view kAltLeft = "\x1b[1;3D";
constexpr std::string_view kCtrlDelete = "\x1b[3;5~";
constexpr std::string_view kBackspace = "\x7f";
constexpr std::string_view kEnter = "\r";

ReadResult Read(FakeTerminal& terminal, std::string_view prompt = "> ", const ReadOptions& options = {})
{
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    return editor.ReadLine(prompt, options);
}

std::string Line(FakeTerminal& terminal)
{
    const ReadResult result = Read(terminal);
    CHECK(result.status == ReadStatus::Line);
    return result.text;
}

} // namespace

TEST_CASE("Typing and Enter return the line")
{
    FakeTerminal terminal;
    terminal.Type("hello").Type(kEnter);
    CHECK(Line(terminal) == "hello");
    CHECK(terminal.screen.Row(0) == "> hello");
    CHECK(terminal.screen.CursorRow() == 1);
    CHECK(terminal.screen.CursorColumn() == 0);
    CHECK(terminal.rawDepth == 0);
    REQUIRE(terminal.rawKinds.size() == 1);
    CHECK(terminal.rawKinds[0] == RawKind::Editor);
}

TEST_CASE("Moving the cursor and inserting")
{
    FakeTerminal terminal;
    terminal.Type("helo").Type(kLeft).Type("l").Type("\x01").Type("x").Type(kEnd).Type("!").Type(kEnter);
    CHECK(Line(terminal) == "xhello!");

    FakeTerminal other;
    other.Type("bc").Type(kHome).Type("a").Type("\x05").Type("d").Type("\x02").Type("-").Type("\x06").Type("+");
    other.Type(kEnter);
    CHECK(Line(other) == "abc-d+");
}

TEST_CASE("Word movement with Ctrl, Alt and the Emacs keys")
{
    FakeTerminal terminal;
    terminal.Type("cd /work/github").Type(kCtrlLeft).Type("my-").Type(kEnter);
    CHECK(Line(terminal) == "cd /work/my-github");

    FakeTerminal alt;
    alt.Type("one two three")
        .Type(kAltLeft)
        .Type("\x1b"
              "b")
        .Type("[")
        .Type("\x1b"
              "f")
        .Type("]")
        .Type(kCtrlRight)
        .Type("!")
        .Type(kEnter);
    CHECK(Line(alt) == "one [two] three!");
}

TEST_CASE("Deleting characters and words")
{
    FakeTerminal backspace;
    backspace.Type("abcd").Type(kBackspace).Type(kLeft).Type(kDelete).Type(kEnter);
    CHECK(Line(backspace) == "ab");

    FakeTerminal ctrlW;
    ctrlW.Type("cat /work/github").Type("\x17").Type(kEnter);
    CHECK(Line(ctrlW) == "cat ");

    FakeTerminal altBackspace;
    altBackspace.Type("cat /work/github").Type("\x1b\x7f").Type(kEnter);
    CHECK(Line(altBackspace) == "cat /work/");

    FakeTerminal ctrlBackspace;
    ctrlBackspace.Type("cat /work/github").Type("\x08").Type(kEnter);
    CHECK(Line(ctrlBackspace) == "cat /work/");

    FakeTerminal forward;
    forward.Type("one two three")
        .Type(kHome)
        .Type("\x1b"
              "d")
        .Type(kCtrlDelete)
        .Type(kEnter);
    CHECK(Line(forward) == " three");

    FakeTerminal lines;
    lines.Type("hello world").Type(kCtrlLeft).Type("\x0b").Type(kEnter);
    CHECK(Line(lines) == "hello ");

    FakeTerminal start;
    start.Type("hello world").Type(kCtrlLeft).Type("\x15").Type(kEnter);
    CHECK(Line(start) == "world");
}

TEST_CASE("Kill and yank")
{
    FakeTerminal terminal;
    terminal.Type("one two").Type("\x17\x17").Type("zero ").Type("\x19").Type(kEnter);
    CHECK(Line(terminal) == "zero one two");
}

TEST_CASE("Transpose and undo")
{
    FakeTerminal transpose;
    transpose.Type("ab").Type("\x14").Type(kEnter);
    CHECK(Line(transpose) == "ba");

    FakeTerminal undo;
    undo.Type("abc").Type(kCtrlLeft).Type("\x0b").Type("\x1f").Type(kEnter);
    CHECK(Line(undo) == "abc");
}

TEST_CASE("Ctrl-C interrupts and Ctrl-D ends input on an empty line")
{
    FakeTerminal interrupt;
    interrupt.Type("abc").Type("\x03");
    const ReadResult interrupted = Read(interrupt);
    CHECK(interrupted.status == ReadStatus::Interrupted);
    CHECK(interrupted.text == "abc");
    CHECK(interrupt.screen.Row(0) == "> abc^C");
    CHECK(interrupt.screen.CursorRow() == 1);

    FakeTerminal eof;
    eof.Type("\x04");
    CHECK(Read(eof).status == ReadStatus::Eof);

    FakeTerminal deleting;
    deleting.Type("ab").Type(kLeft).Type("\x04").Type(kEnter);
    CHECK(Line(deleting) == "a");
}

TEST_CASE("A timeout ends the read with what was typed")
{
    FakeTerminal terminal;
    terminal.Type("ab").Timeout();
    ReadOptions options;
    options.timeout = std::chrono::minutes(10);
    const ReadResult result = Read(terminal, "> ", options);
    CHECK(result.status == ReadStatus::Timeout);
    CHECK(result.text == "ab");
}

TEST_CASE("The end of the input is Eof")
{
    FakeTerminal terminal;
    terminal.Type("ab");
    CHECK(Read(terminal).status == ReadStatus::Eof);
}

TEST_CASE("History on the arrows and Ctrl-P, Ctrl-N")
{
    FakeTerminal terminal;
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    terminal.Type("first").Type(kEnter).Type("second").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "first");
    CHECK(editor.ReadLine("> ").text == "second");
    CHECK(editor.GetHistory().Size() == 2);

    terminal.Type("draft").Type(kUp).Type(kUp).Type(kDown).Type(kDown).Type("!").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "draft!");

    terminal.Type("\x10\x10\x10").Type(kEnter); // Ctrl-P stops at the oldest
    CHECK(editor.ReadLine("> ").text == "first");

    terminal.Type(kUp).Type("\x0e").Type(kEnter);
    CHECK(editor.ReadLine("> ").text.empty());
}

TEST_CASE("Lines starting with a space and reads without history are not recorded")
{
    FakeTerminal terminal;
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    terminal.Type(" set password hunter2").Type(kEnter);
    editor.ReadLine("> ");
    CHECK(editor.GetHistory().Empty());

    ReadOptions noHistory;
    noHistory.useHistory = false;
    terminal.Type("private").Type(kEnter);
    editor.ReadLine("> ", noHistory);
    CHECK(editor.GetHistory().Empty());

    editor.GetHistory().Add("older");
    terminal.Type(kUp).Type(kEnter);
    CHECK(editor.ReadLine("> ", noHistory).text.empty());
}

TEST_CASE("Reverse incremental search")
{
    FakeTerminal terminal;
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    editor.GetHistory().Add("git push");
    editor.GetHistory().Add("ls /work");
    editor.GetHistory().Add("git pull");

    terminal.Type("\x12").Type("git").Timeout();
    ReadOptions options;
    options.timeout = std::chrono::seconds(1);
    CHECK(editor.ReadLine("> ", options).text == "git pull");
    CHECK(terminal.TakeOutput().find("(reverse-i-search)'git': git pull") != std::string::npos);

    terminal.Type("\x12").Type("git").Type("\x12").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "git push");
    CHECK(terminal.screen.Row(1) == "> git push"); // the accepted line shows the normal prompt

    terminal.Type("ls").Type("\x12").Type("zzz").Timeout();
    editor.ReadLine("> ", options);
    CHECK(terminal.TakeOutput().find("(failed reverse-i-search)'zzz': ls") != std::string::npos);

    terminal.Type("draft").Type("\x12").Type("work").Type("\x07").Type(kEnter); // Ctrl-G: back to the draft
    CHECK(editor.ReadLine("> ").text == "draft");

    terminal.Type("\x12").Type("work").Type("\x1b").Type(kEnd).Type("/x").Type(kEnter); // Escape keeps the match
    CHECK(editor.ReadLine("> ").text == "ls /work/x");

    terminal.Type("\x12").Type("ls").Type(kRight).Type("!").Type(kEnter); // other keys end the search, then act
    CHECK(editor.ReadLine("> ").text == "l!s /work/x");
}

TEST_CASE("Tab completes like bash")
{
    FakeTerminal terminal({ 40, 10 });
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    editor.SetCompleter([](std::string_view line, std::size_t cursor) {
        const std::size_t start = line.rfind(' ', cursor == 0 ? 0 : cursor - 1);
        Completion completion;
        completion.start = start == std::string_view::npos ? 0 : start + 1;
        completion.end = cursor;
        const std::string_view word = line.substr(completion.start, cursor - completion.start);
        for (const char* name : { "help", "plugins", "profile-list", "profile-use", "pwd" })
        {
            if (std::string_view(name).starts_with(word))
            {
                completion.candidates.push_back({ name, {} });
            }
        }
        return completion;
    });

    terminal.Type("he\t").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "help ");

    terminal.Type("pro\t").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "profile-");

    terminal.Type("p\t").Type("\t").Type("l\t").Type(kEnter);
    const ReadResult listed = editor.ReadLine("> ");
    CHECK(listed.text == "plugins ");
    const std::vector<std::string> rows = terminal.screen.Rows();
    REQUIRE(rows.size() >= 4);
    CHECK(rows[rows.size() - 4] == "> p");
    CHECK(rows[rows.size() - 3] == "plugins       profile-use"); // in columns, sorted down
    CHECK(rows[rows.size() - 2] == "profile-list  pwd");
    CHECK(rows.back() == "> plugins");
}

TEST_CASE("Tab asks before listing many candidates")
{
    FakeTerminal terminal({ 40, 10 });
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    editor.SetCompleter([](std::string_view, std::size_t cursor) {
        Completion completion;
        completion.end = cursor;
        for (int i = 0; i < 150; ++i)
        {
            completion.candidates.push_back({ "item" + std::to_string(i), {} });
        }
        return completion;
    });
    terminal.Type("\t").Type("\t").Type("n").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "item");
    CHECK(terminal.output.find("Display all 150 possibilities? (y or n)") != std::string::npos);
    CHECK(terminal.output.find("item149") == std::string::npos);
}

TEST_CASE("A completer that throws offers nothing")
{
    FakeTerminal terminal;
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    editor.SetCompleter(
        [](std::string_view, std::size_t) -> Completion { throw std::runtime_error("bug in a plugin"); });
    terminal.Type("x\t\t").Type(kEnter);
    CHECK(editor.ReadLine("> ").text == "x");
}

TEST_CASE("A paste is inserted as text, with line breaks as spaces")
{
    FakeTerminal terminal;
    terminal.Type("\x1b[200~a\nb\tc\x01\x1b[201~").Type(kEnter);
    CHECK(Line(terminal) == "a b c");
}

TEST_CASE("Initial text can be edited")
{
    FakeTerminal terminal;
    terminal.Type("\x17").Type("new").Type(kEnter);
    ReadOptions options;
    options.initial = "old value";
    CHECK(Read(terminal, "> ", options).text == "old new");
}

TEST_CASE("Long lines wrap and wide characters line up")
{
    FakeTerminal terminal({ 10, 5 });
    terminal.Type("abcdefghij\xE4\xB8\xAD\xE6\x96\x87").Timeout();
    ReadOptions options;
    options.timeout = std::chrono::seconds(1);
    Read(terminal, "> ", options);
    CHECK(terminal.screen.Row(0) == "> abcdefgh");
    CHECK(terminal.screen.Row(1) == "ij\xE4\xB8\xAD\xE6\x96\x87");

    FakeTerminal moving({ 10, 5 });
    moving.Type("abcdefghij\xE4\xB8\xAD\xE6\x96\x87").Type(kLeft).Type(kLeft).Type(kLeft).Type("X").Type(kEnter);
    CHECK(Line(moving) == "abcdefghiXj\xE4\xB8\xAD\xE6\x96\x87");
    CHECK(moving.screen.Row(0) == "> abcdefgh");
    CHECK(moving.screen.Row(1) == "iXj\xE4\xB8\xAD\xE6\x96\x87");
}

TEST_CASE("The cursor follows wide characters and wrapped rows")
{
    FakeTerminal terminal({ 10, 5 });
    terminal.Type("\xE4\xB8\xAD\xE6\x96\x87").Type(kLeft).Type(kEnd).Type("abcdef").Type(kHome).Type(kEnd);
    terminal.Type(kEnter);
    Line(terminal);
    // cursors[k] is where the cursor was while the editor waited for key k.
    REQUIRE(terminal.cursors.size() == 13);
    CHECK(terminal.cursors[0] == std::pair{ 0, 2 });
    CHECK(terminal.cursors[2] == std::pair{ 0, 6 }); // after the two wide characters
    CHECK(terminal.cursors[3] == std::pair{ 0, 4 }); // Left: before the second
    CHECK(terminal.cursors[8] == std::pair{ 1, 0 }); // "> 中文abcd" fills the row exactly
    CHECK(terminal.cursors[9] == std::pair{ 1, 1 });
    CHECK(terminal.cursors[10] == std::pair{ 1, 2 }); // "ef" on the next row
    CHECK(terminal.cursors[11] == std::pair{ 0, 2 }); // Home
    CHECK(terminal.cursors[12] == std::pair{ 1, 2 }); // End
}

TEST_CASE("A colored prompt of several lines")
{
    FakeTerminal terminal({ 20, 5 });
    terminal.Type("abc").Type(kEnter);
    CHECK(Read(terminal, "\x1b[1mtop\x1b[0m\n\x01\x1b[32m\x02> \x01\x1b[0m\x02").text == "abc");
    CHECK(terminal.screen.Text() == "top\n> abc");
}

TEST_CASE("Earlier output without a line break is kept")
{
    FakeTerminal terminal({ 20, 5 });
    terminal.Write("partial");
    terminal.Type("x").Type(kEnter);
    Line(terminal);
    CHECK(terminal.screen.Text() == "partial%\n> x");
}

TEST_CASE("Resizing the window redraws")
{
    FakeTerminal terminal({ 10, 5 });
    terminal.Type("abc").ResizeTo({ 20, 5 }).Type("d").Type(kEnter);
    CHECK(Line(terminal) == "abcd");
    CHECK(terminal.screen.Row(0) == "> abcd");
}

TEST_CASE("Ctrl-L clears the screen")
{
    FakeTerminal terminal({ 20, 5 });
    terminal.Write("junk\r\n");
    terminal.Type("a").Type("\x0c").Type("b").Type(kEnter);
    CHECK(Line(terminal) == "ab");
    CHECK(terminal.screen.Text() == "> ab");
}

TEST_CASE("Ctrl-Z suspends where there is job control, and undoes elsewhere")
{
    FakeTerminal posix;
    posix.canSuspend = true;
    posix.Type("a").Type("\x1a").Type("b").Type(kEnter);
    CHECK(Line(posix) == "ab");
    CHECK(posix.suspends == 1);

    FakeTerminal windows;
    windows.Type("ab").Type("\x1a").Type(kEnter);
    CHECK(Line(windows).empty());
    CHECK(windows.suspends == 0);
}

TEST_CASE("Without a terminal, lines come from the fallback stream")
{
    std::istringstream in("one\r\ntwo\n");
    std::ostringstream prompts;
    LineEditor editor(nullptr, in, &prompts);
    CHECK(editor.ReadLine("\x1b[1m>\x1b[0m ").text == "one");
    CHECK(prompts.str() == "> ");
    CHECK(editor.ReadLine("> ").text == "two");
    CHECK(editor.ReadLine("> ").status == ReadStatus::Eof);
}

TEST_CASE("A terminal without escape sequences reads from the fallback stream")
{
    FakeTerminal terminal;
    terminal.vt = false;
    std::istringstream in("plain\n");
    LineEditor editor(&terminal, in);
    CHECK(editor.ReadLine("> ").text == "plain");
    CHECK(terminal.output.empty());
}

TEST_CASE("A sensitive value is edited in view, then masked")
{
    FakeTerminal terminal;
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    terminal.Type(kBackspace).Type("3").Type(kEnter);
    StringSecret sink;
    ReadOptions options;
    options.initial = "hunter2";
    CHECK(editor.ReadLine("> ", sink, options) == ReadStatus::Line);
    CHECK(sink.value == "hunter3");
    CHECK(terminal.screen.Row(0) == "> ******");
    CHECK(editor.GetHistory().Empty());

    terminal.Type("x").Type("\x03");
    CHECK(editor.ReadLine("> ", sink, options) == ReadStatus::Interrupted);
    CHECK(sink.value.empty());
}
