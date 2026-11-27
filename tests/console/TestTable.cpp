#include <pash/console/Style.h>
#include <pash/console/Table.h>
#include <pash/console/Text.h>

#include <doctest/doctest.h>

#include <sstream>
#include <string>
#include <vector>

using namespace pash::console;

TEST_CASE("A table aligns its columns by display width")
{
    Table table({ { "Field" }, { "Value" } });
    table.AddRow({ "user", "alice" });
    table.AddRow({ "\xE5\xAF\x86\xE7\xA0\x81", "******" }); // two wide characters
    std::ostringstream out;
    table.Print(out);
    CHECK(out.str() == "Field  Value\n"
                       "user   alice\n"
                       "\xE5\xAF\x86\xE7\xA0\x81   ******\n");
}

TEST_CASE("A table without headers, with right alignment and ragged rows")
{
    Table table({ { "", Align::Right }, {} });
    table.AddRow({ "1", "one" });
    table.AddRow({ "10", "ten", "extra" });
    table.AddRow({ "3" });
    std::ostringstream out;
    table.Print(out);
    CHECK(out.str() == " 1  one\n"
                       "10  ten  extra\n"
                       " 3\n");
}

TEST_CASE("Table cells are escaped, and styled only when the stream has color")
{
    Table table;
    table.AddRow({ Cell("a\x1b[31mb"), Cell("x", Style().Fg(color::Green)) });
    std::ostringstream plain;
    table.Print(plain);
    CHECK(plain.str() == "a^[[31mb  x\n");

    std::ostringstream colored;
    EnableColor(colored, ColorDepth::Basic);
    table.Print(colored);
    CHECK(colored.str() == "a^[[31mb  \x1b[32mx\x1b[0m\n");
}

TEST_CASE("PrintTree draws branches")
{
    TreeNode root{ "/", {}, {} };
    root.children.push_back({ "work", styles::Group, { { "github", {}, {} }, { "gitlab", {}, {} } } });
    root.children.push_back({ "personal", {}, {} });

    std::ostringstream unicode;
    PrintTree(unicode, root);
    CHECK(unicode.str() == "/\n"
                           "\xE2\x94\x9C\xE2\x94\x80\xE2\x94\x80 work\n"
                           "\xE2\x94\x82   \xE2\x94\x9C\xE2\x94\x80\xE2\x94\x80 github\n"
                           "\xE2\x94\x82   \xE2\x94\x94\xE2\x94\x80\xE2\x94\x80 gitlab\n"
                           "\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80 personal\n");

    std::ostringstream ascii;
    TreeOptions options;
    options.unicode = false;
    PrintTree(ascii, root, options);
    CHECK(ascii.str() == "/\n"
                         "|-- work\n"
                         "|   |-- github\n"
                         "|   `-- gitlab\n"
                         "`-- personal\n");
}

namespace
{

std::string Columns(std::vector<ColumnItem> items, std::size_t width, const ColumnOptions& options = {})
{
    std::ostringstream out;
    PrintColumns(out, items, width, options);
    return out.str();
}

std::vector<ColumnItem> Plain(std::initializer_list<const char*> texts)
{
    std::vector<ColumnItem> items;
    for (const char* text : texts)
    {
        items.push_back({ {}, Cell(text) });
    }
    return items;
}

} // namespace

TEST_CASE("PrintColumns fills columns downwards, in as few rows as fit")
{
    const auto items = Plain({ "home/", "work/", "github", "gitlab", "mail" });
    CHECK(Columns(items, 80) == "home/  work/  github  gitlab  mail\n");
    // 30 columns: two rows of three columns, filled downwards.
    CHECK(Columns(items, 30) == "home/  github  mail\n"
                                "work/  gitlab\n");
    CHECK(Columns(items, 6) == "home/\nwork/\ngithub\ngitlab\nmail\n");
    CHECK(Columns({}, 80).empty());
    // Too wide for any width: one per line.
    CHECK(Columns(Plain({ "a-very-long-name", "b" }), 4) == "a-very-long-name\nb\n");
}

TEST_CASE("PrintColumns indents, and with the same cell width separate lists line up")
{
    const ColumnOptions options{ .indent = 2, .cellWidth = 6 };
    CHECK(Columns(Plain({ "a", "bb", "ccc" }), 24, options) == "  a       bb      ccc\n");
    CHECK(Columns(Plain({ "dddd", "e" }), 24, options) == "  dddd    e\n");
    // The indent counts: 2 + 6 + 2 + 6 + 2 + 6 is one too many for 23, so two rows.
    CHECK(Columns(Plain({ "a", "bb", "ccc" }), 23, options) == "  a       ccc\n"
                                                               "  bb\n");
    // An item wider than the cell widens its column.
    CHECK(Columns(Plain({ "a-long-one", "b" }), 80, options) == "  a-long-one  b\n");
}

TEST_CASE("PrintColumns right-aligns tags, measures wide characters and escapes")
{
    std::vector<ColumnItem> items;
    for (int i = 1; i <= 10; ++i)
    {
        items.push_back({ "$" + std::to_string(i), Cell(i == 3 ? "\xE5\xAF\x86" : "x") });
    }
    items.push_back({ "$11", Cell("bad\x1b]52;c;x\x07") });
    const std::string out = Columns(items, 40);
    CHECK(out.find("\x1b") == std::string::npos);
    CHECK(out.find(" $1 x") == 0); // padded to the width of "$11"
    // A wide character counts as two columns, so its column is as wide as "$3 xx" would be.
    CHECK(Columns({ { "$1", Cell("\xE5\xAF\x86") }, { "$2", Cell("y") } }, 80) == "$1 \xE5\xAF\x86  $2 y\n");
}

TEST_CASE("PrintColumns styles only on a colored stream")
{
    std::ostringstream plain;
    PrintColumns(plain, std::vector<ColumnItem>{ { "$1", Cell("work/", styles::Group) } }, 80);
    CHECK(plain.str() == "$1 work/\n");

    std::ostringstream colored;
    EnableColor(colored, ColorDepth::Basic);
    PrintColumns(colored, std::vector<ColumnItem>{ { "$1", Cell("work/", styles::Group) } }, 80);
    CHECK(colored.str().find("\x1b[") != std::string::npos);
    CHECK(StripEscapes(colored.str()) == "$1 work/\n");
}
