#include "FakeTerminal.h"

#include <pash/console/Error.h>
#include <pash/console/ListView.h>

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <vector>

using namespace pash::console;
using pash::console::test::FakeConsole;

namespace
{

ListLine Line(std::string text, bool selectable = true)
{
    return { { { std::move(text), {} } }, selectable };
}

std::vector<ListLine> Rows(int count)
{
    std::vector<ListLine> rows;
    for (int i = 0; i < count; ++i)
    {
        rows.push_back(Line("row " + std::to_string(i)));
    }
    return rows;
}

} // namespace

TEST_CASE("a list view draws its header, its rows with the selection, and its footer")
{
    FakeConsole fake({ 40, 10 });
    fake.Fake().recordScreens = true;
    fake.Fake().Type("x");
    {
        ListView view(fake.console);
        view.SetHeader({ Line("Pick one", false) });
        view.SetRows({ Line("first"), Line("second\nwith a second line"), Line("", false), Line("last") });
        view.SetFooter({ Line("x: choose", false) });
        const auto key = view.NextKey();
        REQUIRE(key);
        CHECK(key->key == Key::Char);
        CHECK(key->codepoint == U'x');
        REQUIRE(fake.Fake().screens.size() == 1);
        CHECK(fake.Fake().screens[0] == "Pick one\n"
                                        "\xE2\x9D\xAF first\n"
                                        "  second\n"
                                        "  with a second line\n"
                                        "\n"
                                        "  last\n"
                                        "x: choose");
        CHECK(fake.Fake().rawDepth == 1);
        CHECK(fake.Fake().screen.CursorRow() == 1); // on the selected row
    }
    // Gone with the view.
    CHECK(fake.Fake().screen.Text().empty());
    CHECK(fake.Fake().rawDepth == 0);
}

TEST_CASE("the view moves the selection itself, skipping lines that cannot be selected, and returns other keys")
{
    FakeConsole fake({ 40, 20 });
    ListView view(fake.console);
    view.SetRows({ Line("a"), Line("", false), Line("b"), Line("c") });
    const auto selectedAfter = [&](std::string_view keys) {
        fake.Fake().Type(keys).Type("!");
        const auto key = view.NextKey();
        REQUIRE(key);
        CHECK(key->codepoint == U'!');
        return view.Selected();
    };
    CHECK(view.Selected() == 0);
    CHECK(selectedAfter("\x1b[B") == 2); // over the blank line
    CHECK(selectedAfter("j") == 3);
    CHECK(selectedAfter("\x1b[B") == 0); // wraps around
    CHECK(selectedAfter("\x1b[A") == 3);
    CHECK(selectedAfter("k") == 2);
    CHECK(selectedAfter("\x1b[H") == 0); // Home
    CHECK(selectedAfter("\x1b[F") == 3); // End
    CHECK(selectedAfter("\x10") == 2);   // Ctrl-P
    CHECK(selectedAfter("\x0e") == 3);   // Ctrl-N

    // Alt and Shift with the arrows are for the caller: forms move rows with them.
    fake.Fake().Type("\x1b[1;3A");
    auto key = view.NextKey();
    REQUIRE(key);
    CHECK(key->key == Key::Up);
    CHECK(key->modifiers == Modifier::Alt);
    fake.Fake().Type("\x1b[1;2B");
    key = view.NextKey();
    REQUIRE(key);
    CHECK(key->key == Key::Down);
    CHECK(key->modifiers == Modifier::Shift);
    CHECK(view.Selected() == 3);

    view.Select(1); // the blank line: the next row that can be selected
    CHECK(view.Selected() == 2);
    view.SetRows({ Line("only") });
    CHECK(view.Selected() == 0);
}

TEST_CASE("a long list shows the part around the selection, and the header and footer stay")
{
    FakeConsole fake({ 30, 6 });
    fake.Fake().recordScreens = true;
    ListView view(fake.console);
    view.SetHeader({ Line("Header", false) });
    view.SetRows(Rows(20));
    view.SetFooter({ Line("Footer", false) });
    fake.Fake().Type("\x1b[F").Type("!");
    REQUIRE(view.NextKey());
    const std::string& screen = fake.Fake().screens.back();
    CHECK(screen.starts_with("Header\n"));
    CHECK(screen.ends_with("\xE2\x9D\xAF row 19\nFooter"));
    CHECK(screen.find("row 17") != std::string::npos);
    CHECK(screen.find("row 16") == std::string::npos); // 6 rows: the header, 3 rows, the footer, and one spare

    // PageUp moves by half a window.
    fake.Fake().Type("\x1b[5~").Type("!");
    REQUIRE(view.NextKey());
    CHECK(view.Selected() == 16);
    CHECK(fake.Fake().screens.back().find("\xE2\x9D\xAF row 16") != std::string::npos);
}

TEST_CASE("a list view follows the window's size")
{
    FakeConsole fake({ 30, 6 });
    fake.Fake().recordScreens = true;
    ListView view(fake.console);
    view.SetRows(Rows(10));
    fake.Fake().ResizeTo({ 30, 12 }).Type("!");
    REQUIRE(view.NextKey());
    CHECK(fake.Fake().screens.back().find("row 9") != std::string::npos);
}

TEST_CASE("a list view can time out, and gives way to a prompt")
{
    FakeConsole fake({ 40, 10 });
    ListView view(fake.console);
    view.SetRows(Rows(2));
    fake.Fake().Timeout();
    CHECK_FALSE(view.NextKey(std::chrono::milliseconds(10)));
    // Without a timeout, a pause is just a pause.
    fake.Fake().Timeout().Type("!");
    REQUIRE(view.NextKey());

    view.Suspend();
    CHECK(fake.Fake().screen.Text().empty());
    CHECK(fake.Fake().rawDepth == 0);
    fake.Fake().Type("!");
    REQUIRE(view.NextKey());
    CHECK(fake.Fake().screen.Text().find("row 1") != std::string::npos);

    view.Close("done: row 0");
    CHECK(fake.Fake().screen.Text() == "done: row 0");
    CHECK(fake.Fake().rawDepth == 0);
}

TEST_CASE("a list view needs a terminal with escape sequences")
{
    FakeConsole none({ 40, 10 }, true, false);
    CHECK_THROWS_AS(ListView{ none.console }, NoTerminalError);
    FakeConsole dumb({ 40, 10 });
    dumb.Fake().vt = false;
    CHECK_THROWS_AS(ListView{ dumb.console }, Error);
}
