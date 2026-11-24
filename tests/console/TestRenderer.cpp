// The renderer is internal to the console library; this suite compiles it directly (tests/CMakeLists.txt).
#include "FakeTerminal.h"
#include "Renderer.h"

#include <doctest/doctest.h>

#include <string>

using namespace pash::console;
using pash::console::detail::Frame;
using pash::console::detail::FrameLayout;
using pash::console::detail::Renderer;
using pash::console::detail::ScreenCell;
using pash::console::test::FakeTerminal;

namespace
{

Frame Layout(std::size_t columns, std::string_view prompt, std::string_view text, bool lineBreaks = false)
{
    FrameLayout layout(columns);
    layout.AddRaw(prompt);
    layout.AddText(text, {}, 0, lineBreaks);
    return layout.Finish();
}

} // namespace

TEST_CASE("A frame wraps by display width")
{
    const Frame frame = Layout(10, "> ", "abcdefghij");
    REQUIRE(frame.rows.size() == 2);
    CHECK(frame.rows[0].bytes == "> abcdefgh");
    CHECK(frame.rows[0].width == 10);
    CHECK_FALSE(frame.rows[0].hardBreak);
    CHECK(frame.rows[1].bytes == "ij");
    CHECK(frame.cursor == ScreenCell{ 1, 2 });
    CHECK(frame.CellOf(0) == ScreenCell{ 0, 2 });
    CHECK(frame.CellOf(8) == ScreenCell{ 1, 0 });
    CHECK(frame.CellOf(10) == ScreenCell{ 1, 2 });
}

TEST_CASE("A wide character that does not fit moves to the next row")
{
    const Frame frame = Layout(5, "", "abcd\xE4\xB8\xAD");
    REQUIRE(frame.rows.size() == 2);
    CHECK(frame.rows[0].bytes == "abcd ");
    CHECK(frame.rows[1].bytes == "\xE4\xB8\xAD");
    CHECK(frame.CellOf(4) == ScreenCell{ 1, 0 });
    CHECK(frame.cursor == ScreenCell{ 1, 2 });
}

TEST_CASE("After an exactly full row the cursor needs a row of its own")
{
    const Frame frame = Layout(5, "> ", "abc");
    REQUIRE(frame.rows.size() == 1);
    CHECK(frame.cursor == ScreenCell{ 1, 0 });
}

TEST_CASE("Prompt escapes and zero-width regions take no cells")
{
    const Frame frame = Layout(20, "\x01\x1b[1m\x02>\x01\x1b[0m\x02 ", "a");
    REQUIRE(frame.rows.size() == 1);
    CHECK(frame.rows[0].width == 3);
    CHECK(frame.rows[0].bytes == "\x1b[1m>\x1b[0m a");
}

TEST_CASE("Control characters in the content are shown in caret notation")
{
    const Frame frame = Layout(20, "", "a\x1b\xC2\x9B");
    CHECK(frame.rows[0].bytes == "a^[\\u009b");
    CHECK(frame.rows[0].width == 9);
}

TEST_CASE("Line breaks in the content")
{
    const Frame frame = Layout(20, "", "ab\ncd", true);
    REQUIRE(frame.rows.size() == 2);
    CHECK(frame.rows[0].hardBreak);
    CHECK(frame.CellOf(2) == ScreenCell{ 0, 2 });
    CHECK(frame.CellOf(3) == ScreenCell{ 1, 0 });
    CHECK(frame.OffsetAt(1, 9) == 5u);
    CHECK(frame.OffsetAt(0, 1) == 1u);
}

TEST_CASE("Styles are restored at the start of each row")
{
    FrameLayout layout(4, ColorDepth::Basic);
    layout.AddText("abcdef", Style().Fg(color::Red), 0);
    const Frame frame = layout.Finish();
    REQUIRE(frame.rows.size() == 2);
    CHECK(frame.rows[1].prefix == "\x1b[31m");
}

TEST_CASE("The renderer redraws a frame in place")
{
    FakeTerminal terminal({ 10, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    renderer.Draw(Layout(10, "> ", "hello"), terminal.Size());
    CHECK(terminal.screen.Row(0) == "> hello");
    CHECK(terminal.screen.CursorColumn() == 7);

    renderer.Draw(Layout(10, "> ", "abcdefghijkl"), terminal.Size());
    CHECK(terminal.screen.Text() == "> abcdefgh\nijkl");

    renderer.Draw(Layout(10, "> ", "hi"), terminal.Size());
    CHECK(terminal.screen.Text() == "> hi");
    CHECK(terminal.screen.CursorRow() == 0);
    CHECK(terminal.screen.CursorColumn() == 4);
}

TEST_CASE("The cursor goes where the frame says, also past an exactly full row")
{
    FakeTerminal terminal({ 5, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");

    Frame frame = Layout(5, "> ", "abc");
    renderer.Draw(frame, terminal.Size());
    CHECK(terminal.screen.Row(0) == "> abc");
    CHECK(terminal.screen.CursorRow() == 1);
    CHECK(terminal.screen.CursorColumn() == 0);

    frame.cursor = ScreenCell{ 0, 3 };
    renderer.Draw(frame, terminal.Size());
    CHECK(terminal.screen.Text() == "> abc");
    CHECK(terminal.screen.CursorRow() == 0);
    CHECK(terminal.screen.CursorColumn() == 3);
}

TEST_CASE("A partial line of earlier output is kept")
{
    FakeTerminal terminal({ 20, 5 });
    terminal.Write("partial");
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    renderer.Draw(Layout(20, "> ", "x"), terminal.Size());
    CHECK(terminal.screen.Text() == "partial%\n> x");

    FakeTerminal clean({ 20, 5 });
    Renderer other(clean);
    other.Begin(clean.Size(), "");
    other.Draw(Layout(20, "> ", "x"), clean.Size());
    CHECK(clean.screen.Text() == "> x");
}

TEST_CASE("Prompt lines before the last are written once")
{
    FakeTerminal terminal({ 20, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "\x01\x1b[1m\x02top\n");
    renderer.Draw(Layout(20, "> ", "a"), terminal.Size());
    renderer.Draw(Layout(20, "> ", "ab"), terminal.Size());
    CHECK(terminal.screen.Text() == "top\n> ab");
}

TEST_CASE("A frame taller than the window shows the rows around the cursor")
{
    FakeTerminal terminal({ 10, 3 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    const Frame frame = Layout(10, "", "0000000000111111111122222222223333333333444444444455555");
    REQUIRE(frame.rows.size() == 6);
    renderer.Draw(frame, terminal.Size());
    CHECK(terminal.screen.Text() == "3333333333\n4444444444\n55555");
    CHECK(terminal.screen.CursorRow() == 2);
}

TEST_CASE("Finish leaves the frame and starts a new line")
{
    FakeTerminal terminal({ 10, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    Frame frame = Layout(10, "> ", "abcdefghijk");
    frame.cursor = ScreenCell{ 0, 3 };
    renderer.Draw(frame, terminal.Size());
    renderer.Finish("^C");
    CHECK(terminal.screen.Text() == "> abcdefgh\nijk^C");
    CHECK(terminal.screen.CursorRow() == 2);
    CHECK(terminal.screen.CursorColumn() == 0);
}

TEST_CASE("Erase removes the frame")
{
    FakeTerminal terminal({ 10, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    renderer.Draw(Layout(10, "> ", "abcdefghijk"), terminal.Size());
    renderer.Erase();
    CHECK(terminal.screen.Text().empty());
    CHECK(terminal.screen.CursorRow() == 0);
}

TEST_CASE("After a resize the renderer assumes the terminal re-wrapped the frame")
{
    FakeTerminal terminal({ 20, 5 });
    Renderer renderer(terminal);
    renderer.Begin(terminal.Size(), "");
    renderer.Draw(Layout(20, "> ", "abcdefghijklmno"), terminal.Size()); // 17 cells on one row
    terminal.TakeOutput();
    renderer.Resized({ 10, 5 });
    renderer.Draw(Layout(10, "> ", "abcdefghijklmno"), { 10, 5 });
    // The cursor was at cell 17, which is on the second row at 10 columns.
    CHECK(terminal.TakeOutput().starts_with("\x1b[?25l\x1b[1A\r\x1b[J"));
}
