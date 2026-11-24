#include "FakeTerminal.h"

#include <pash/console/LineEditor.h>

#include <doctest/doctest.h>

#include <sstream>
#include <string>

using namespace pash::console;
using pash::console::test::FakeTerminal;

namespace
{

ReadResult ReadText(FakeTerminal& terminal, std::string_view prompt = "notes: ", const ReadOptions& options = {})
{
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    return editor.ReadText(prompt, options);
}

} // namespace

TEST_CASE("Enter breaks the line and Ctrl-D finishes")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("line one\rline two").Type("\x04");
    const ReadResult result = ReadText(terminal);
    CHECK(result.status == ReadStatus::Line);
    CHECK(result.text == "line one\nline two");
    // Lines after the first are aligned with the prompt; the hint is gone once editing ends.
    CHECK(terminal.screen.Text() == "notes: line one\n       line two");
    CHECK(terminal.output.find("Ctrl-D to finish, Ctrl-C to cancel") != std::string::npos);
}

TEST_CASE("The continuation prompt and the hint can be chosen")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("a\rb").Type("\x04");
    ReadOptions options;
    options.continuation = "| ";
    options.hint = "";
    CHECK(ReadText(terminal, "> ", options).text == "a\nb");
    CHECK(terminal.screen.Text() == "> a\n| b");
    CHECK(terminal.output.find("Ctrl-D") == std::string::npos);
}

TEST_CASE("Up and Down move between lines and keep the column")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("\x1b[A").Type("\x1b[A").Type("!").Type("\x1b[B").Type("\x1b[B").Type("?").Type("\x04");
    ReadOptions options;
    options.initial = "abcdef\nxy\nlonger line";
    // Up keeps column 13 through the short line to the end of the first; after typing, Down keeps column 9.
    CHECK(ReadText(terminal, "> ", options).text == "abcdef!\nxy\nlonger ?line");

    FakeTerminal goal({ 30, 10 });
    goal.Type("\x1b[A").Type("\x1b[A").Type("^").Type("\x04");
    options.initial = "abcdef\nxy\nlon";
    CHECK(ReadText(goal, "> ", options).text == "abc^def\nxy\nlon"); // the column survives the short line
}

TEST_CASE("Up on the first line goes to the start, Down on the last to the end")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("\x1b[A").Type("\x1b[A").Type("<").Type("\x1b[B").Type("\x1b[B").Type(">").Type("\x04");
    ReadOptions options;
    options.initial = "one\ntwo";
    CHECK(ReadText(terminal, "> ", options).text == "<one\ntwo>");
}

TEST_CASE("Ctrl+Home and Ctrl+End go to the ends of the text, Home and End to those of the line")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("\x1b[1;5H").Type("[").Type("\x1b[1;5F").Type("]").Type("\x1b[A").Type("\x1b[H").Type("(");
    terminal.Type("\x1b[F").Type(")").Type("\x04");
    ReadOptions options;
    options.initial = "ab\ncd";
    CHECK(ReadText(terminal, "> ", options).text == "([ab)\ncd]");
}

TEST_CASE("Ctrl-K at the end of a line joins the next one")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("\x1b[1;5H").Type("\x05").Type("\x0b").Type("\x04");
    ReadOptions options;
    options.initial = "ab\ncd";
    CHECK(ReadText(terminal, "> ", options).text == "abcd");
}

TEST_CASE("Esc then Enter, and Alt+Enter, finish too")
{
    FakeTerminal escape({ 30, 10 });
    escape.Type("a").Type("\x1b").Type("\r");
    CHECK(ReadText(escape).text == "a");

    FakeTerminal alt({ 30, 10 });
    alt.Type("b").Type("\x1b\r");
    CHECK(ReadText(alt).text == "b");
}

TEST_CASE("Tab inserts spaces, and a paste keeps its lines")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("\t").Type("\x1b[200~x\ty\r\nz\x1b[201~").Type("\x04");
    CHECK(ReadText(terminal).text == "    x    y\nz");
}

TEST_CASE("Ctrl-C cancels the text")
{
    FakeTerminal terminal({ 30, 10 });
    terminal.Type("draft\rmore").Type("\x03");
    const ReadResult result = ReadText(terminal);
    CHECK(result.status == ReadStatus::Interrupted);
    CHECK(terminal.screen.Text() == "notes: draft\n       more^C");
}

TEST_CASE("Text taller than the window follows the cursor, and lands in full in the scrollback")
{
    FakeTerminal terminal({ 20, 4 });
    terminal.Type("1\r2\r3\r4\r5\r6").Timeout();
    ReadOptions options;
    options.timeout = std::chrono::seconds(1);
    options.hint = "";
    std::istringstream unused;
    LineEditor editor(&terminal, unused);
    const ReadResult result = editor.ReadText("> ", options);
    CHECK(result.text == "1\n2\n3\n4\n5\n6");

    std::vector<std::string> all = terminal.screen.Scrollback();
    for (const std::string& row : terminal.screen.Rows())
    {
        all.push_back(row);
    }
    const std::vector<std::string> expected = { "> 1", "  2", "  3", "  4", "  5", "  6" };
    REQUIRE(all.size() >= expected.size());
    CHECK(std::vector<std::string>(all.end() - static_cast<long>(expected.size()), all.end()) == expected);
}

TEST_CASE("Without a terminal, text is read to the end of the input")
{
    std::istringstream in("first\r\nsecond\n");
    LineEditor editor(nullptr, in);
    const ReadResult result = editor.ReadText("notes: ");
    CHECK(result.status == ReadStatus::Line);
    CHECK(result.text == "first\nsecond");
    CHECK(editor.ReadText("notes: ").status == ReadStatus::Eof);
}
