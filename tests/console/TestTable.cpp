#include <pash/console/Table.h>

#include <doctest/doctest.h>

#include <sstream>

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
