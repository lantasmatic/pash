#include <pash/sdk/Arguments.h>

#include <doctest/doctest.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace pash;
using sdk::Arguments;

namespace
{

sdk::ArgSpec MakeSpec()
{
    sdk::ArgSpec spec;
    spec.Flag("verbose", "-v", "More output");
    spec.Option("count", "-n", "How many").Integer(1, 9).Default("3");
    spec.Option("name", "--name", "A name");
    spec.Option("tag", "-t", "Tags").Repeatable();
    spec.Positional("words", "Words").Many();
    return spec;
}

sdk::ArgSpec MakeTree()
{
    sdk::ArgSpec spec;
    spec.Flag("force", "-f", "");
    sdk::ArgSpec& rename = spec.Subcommand("rename", "");
    rename.Positional("old", "").Required();
    rename.Positional("new", "").Required();
    sdk::ArgSpec& move = spec.Subcommand("move", "");
    move.Positional("field", "").Required();
    move.Option("to", "--to", "").Integer().Default("1");
    move.Subcommand("deep", "").Flag("deeper", "--deeper", "");
    return spec;
}

} // namespace

TEST_CASE("nothing given: defaults apply, Has() stays false")
{
    const sdk::ArgSpec spec = MakeSpec();
    const Arguments args(spec);

    CHECK_FALSE(args.Has("verbose"));
    CHECK_FALSE(args.Flag("verbose"));
    CHECK(args.Count("verbose") == 0);

    CHECK_FALSE(args.Has("count"));
    CHECK(args.Get("count") == "3");
    CHECK(args.Integer("count") == 3);
    CHECK(args.All("count").empty()); // defaults are not values

    CHECK_FALSE(args.Get("name").has_value());
    CHECK(args.GetOr("name", "anonymous") == "anonymous");
    CHECK(args.All("words").empty());
    CHECK(args.Subcommand().empty());
}

TEST_CASE("given values are kept in order, and flags are counted")
{
    const sdk::ArgSpec spec = MakeSpec();
    Arguments args(spec);
    args.AddOccurrence("verbose");
    args.AddOccurrence("verbose");
    args.AddValue("count", "7");
    args.AddValue("tag", "b");
    args.AddValue("tag", "a");
    args.AddValue("words", "x");
    args.AddValue("words", "y");

    CHECK(args.Flag("verbose"));
    CHECK(args.Count("verbose") == 2);
    CHECK(args.Has("count"));
    CHECK(args.Integer("count") == 7);
    CHECK(args.GetInteger("count") == 7);
    CHECK(args.All("tag") == std::vector<std::string>{ "b", "a" });
    CHECK(args.Count("tag") == 2);
    CHECK(args.Get("words") == "x");
    CHECK(args.All("words") == std::vector<std::string>{ "x", "y" });
}

TEST_CASE("plugin mistakes throw logic_error")
{
    const sdk::ArgSpec spec = MakeSpec();
    Arguments args(spec);

    CHECK_THROWS_AS(static_cast<void>(args.Has("cuont")), std::logic_error);
    CHECK_THROWS_AS(static_cast<void>(args.Get("verbose")), std::logic_error);  // a flag
    CHECK_THROWS_AS(static_cast<void>(args.Flag("name")), std::logic_error);    // not a flag
    CHECK_THROWS_AS(static_cast<void>(args.Integer("name")), std::logic_error); // not Integer()
    CHECK_THROWS_AS(static_cast<void>(args.All("verbose")), std::logic_error);  // a flag
    CHECK_THROWS_AS(args.AddValue("verbose", "x"), std::logic_error);
    CHECK_THROWS_AS(args.AddOccurrence("name"), std::logic_error);
    CHECK_THROWS_AS(args.AddValue("nope", "x"), std::logic_error);

    const Arguments empty;
    CHECK_THROWS_AS(static_cast<void>(empty.Has("anything")), std::logic_error);
}

TEST_CASE("Integer() needs a value or a default")
{
    sdk::ArgSpec spec;
    spec.Option("depth", "-L", "").Integer();
    Arguments args(spec);

    CHECK_FALSE(args.GetInteger("depth").has_value());
    CHECK_THROWS_AS(static_cast<void>(args.Integer("depth")), std::logic_error);

    args.AddValue("depth", "-2");
    CHECK(args.Integer("depth") == -2);
}

TEST_CASE("a value that is not an integer is reported, not misread")
{
    sdk::ArgSpec spec;
    spec.Option("depth", "-L", "").Integer();
    Arguments args(spec); // built by hand, so the host's checks did not run
    args.AddValue("depth", "12abc");
    CHECK_THROWS_AS(static_cast<void>(args.Integer("depth")), std::logic_error);
}

TEST_CASE("subcommands: the chosen path is declared, everything else is absent")
{
    const sdk::ArgSpec spec = MakeTree();

    SUBCASE("rename")
    {
        Arguments args(spec, { "rename" });
        args.AddValue("old", "a");
        args.AddValue("new", "b");

        CHECK(args.Subcommand() == "rename");
        CHECK(args.Subcommand(1).empty());
        CHECK(args.Get("old") == "a");
        CHECK_FALSE(args.Flag("force"));
        // Declared under `move`, which was not chosen: absent, not an error.
        CHECK_FALSE(args.Has("field"));
        CHECK_FALSE(args.Get("to").has_value());
        CHECK_FALSE(args.Flag("deeper"));
        CHECK(args.All("field").empty());
        CHECK_THROWS_AS(args.AddValue("field", "x"), std::logic_error);
    }
    SUBCASE("move deep")
    {
        Arguments args(spec, { "move", "deep" });
        args.AddOccurrence("deeper");

        CHECK(args.Subcommands() == std::vector<std::string>{ "move", "deep" });
        CHECK(args.Subcommand(1) == "deep");
        CHECK(args.Integer("to") == 1);
        CHECK(args.Flag("deeper"));
        CHECK_FALSE(args.Has("old"));
    }
    SUBCASE("no subcommand")
    {
        const Arguments args(spec);
        CHECK(args.Subcommand().empty());
        CHECK_FALSE(args.Has("old"));
        CHECK_FALSE(args.Get("to").has_value()); // the default belongs to `move`
    }
    SUBCASE("unknown subcommand")
    {
        CHECK_THROWS_AS(Arguments(spec, { "copy" }), std::invalid_argument);
    }
}

TEST_CASE("a name used by a sibling subcommand is present on the chosen path")
{
    sdk::ArgSpec spec;
    spec.Subcommand("get", "").Positional("key", "").Required();
    spec.Subcommand("set", "").Positional("key", "").Required();

    Arguments args(spec, { "set" });
    args.AddValue("key", "k");
    CHECK(args.Get("key") == "k");
}

TEST_CASE("Arguments are copyable and movable")
{
    const sdk::ArgSpec spec = MakeSpec();
    Arguments args(spec);
    args.AddValue("words", "w");

    const Arguments copy = args;
    const Arguments moved = std::move(args);
    CHECK(copy.Get("words") == "w");
    CHECK(moved.Get("words") == "w");
}
