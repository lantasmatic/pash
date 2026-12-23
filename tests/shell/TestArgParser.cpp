#include "ArgParser.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace pash;
using shell::ParseResult;

namespace
{

ParseResult ParseWith(const sdk::ArgSpec& spec, const std::vector<std::string>& args)
{
    spec.Validate();
    return shell::Parse(spec, "pash test", "A test command", args);
}

/**
 * @brief Parse and require success.
 */
sdk::Arguments Parsed(const sdk::ArgSpec& spec, const std::vector<std::string>& args)
{
    ParseResult result = ParseWith(spec, args);
    INFO("parse error: " << result.text);
    REQUIRE(result.status == ParseResult::Status::Ok);
    return result.arguments;
}

/**
 * @brief Parse and require a usage error; returns its message.
 */
std::string Failed(const sdk::ArgSpec& spec, const std::vector<std::string>& args)
{
    const ParseResult result = ParseWith(spec, args);
    REQUIRE(result.status == ParseResult::Status::Error);
    CHECK_FALSE(result.text.empty());
    return result.text;
}

bool Contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

sdk::ArgSpec RmSpec()
{
    sdk::ArgSpec spec;
    spec.Flag("recursive", "-r,--recursive", "Recurse");
    spec.Flag("force", "-f,--force", "Do not ask");
    spec.Flag("verbose", "-v", "More output");
    spec.Positional("paths", "Paths to remove").Kind(sdk::ValueKind::Path).Many().Required();
    return spec;
}

} // namespace

TEST_CASE("flags: bundled, long and counted")
{
    const sdk::ArgSpec spec = RmSpec();

    const sdk::Arguments args = Parsed(spec, { "-rf", "/old", "-vvv", "/older" });
    CHECK(args.Flag("recursive"));
    CHECK(args.Flag("force"));
    CHECK(args.Count("verbose") == 3);
    CHECK(args.All("paths") == std::vector<std::string>{ "/old", "/older" });

    const sdk::Arguments longForm = Parsed(spec, { "--recursive", "/old" });
    CHECK(longForm.Flag("recursive"));
    CHECK_FALSE(longForm.Flag("force"));

    // A flag takes no value, not even `--force=false`.
    Failed(spec, { "--force=false", "/old" });
}

TEST_CASE("a digit works as a short switch")
{
    // ls -1
    sdk::ArgSpec spec;
    spec.Positional("group", "Group").Kind(sdk::ValueKind::Group);
    spec.Flag("one-per-line", "-1", "One per line");

    const sdk::Arguments args = Parsed(spec, { "-1", "/work" });
    CHECK(args.Flag("one-per-line"));
    CHECK(args.Get("group") == "/work");
}

TEST_CASE("unknown options and missing required positionals are usage errors")
{
    const sdk::ArgSpec spec = RmSpec();
    CHECK(Contains(Failed(spec, { "--bogus", "/old" }), "--bogus"));
    Failed(spec, {});
}

TEST_CASE("the -- separator ends the options")
{
    const sdk::ArgSpec spec = RmSpec();
    const sdk::Arguments args = Parsed(spec, { "-r", "--", "-weird-name" });
    CHECK(args.Flag("recursive"));
    CHECK(args.All("paths") == std::vector<std::string>{ "-weird-name" });
}

TEST_CASE("option values: separate, attached and with =")
{
    sdk::ArgSpec spec;
    spec.Option("count", "-n,--count", "How many").Integer(1, 9).Default("1");
    spec.Option("name", "--name", "A name");

    CHECK(Parsed(spec, { "-n", "5" }).Integer("count") == 5);
    CHECK(Parsed(spec, { "-n5" }).Integer("count") == 5);
    CHECK(Parsed(spec, { "--count=5" }).Integer("count") == 5);
    CHECK(Parsed(spec, { "--count", "5" }).Integer("count") == 5);
    CHECK(Parsed(spec, {}).Integer("count") == 1);
    CHECK(Parsed(spec, { "--name", "two words" }).Get("name") == "two words");

    Failed(spec, { "--name" }); // missing value
}

TEST_CASE("integers are checked against their range")
{
    sdk::ArgSpec spec;
    spec.Option("count", "-n", "How many").Integer(1, 9);
    spec.Option("depth", "-L", "Depth").Integer(0);
    spec.Option("offset", "--offset", "Offset").Integer();

    CHECK(Contains(Failed(spec, { "-n", "0" }), "not between 1 and 9"));
    CHECK(Contains(Failed(spec, { "-n", "10" }), "not between 1 and 9"));
    CHECK(Contains(Failed(spec, { "-n", "x" }), "is not an integer"));
    CHECK(Contains(Failed(spec, { "-n", "5x" }), "is not an integer"));
    CHECK(Contains(Failed(spec, { "-L", "-1" }), "less than 0"));
    CHECK(Parsed(spec, { "--offset", "-12" }).Integer("offset") == -12);
    CHECK(Parsed(spec, { "-n", "9" }).Integer("count") == 9);
}

TEST_CASE("choices are checked")
{
    sdk::ArgSpec spec;
    spec.Positional("field", "Field").Kind(sdk::ValueKind::Field).Required();
    spec.Positional("state", "on or off").Choice({ "on", "off" }).Required();

    CHECK(Parsed(spec, { "password", "on" }).Get("state") == "on");
    CHECK(Contains(Failed(spec, { "password", "maybe" }), "not one of on,off"));
}

TEST_CASE("hidden choices are checked, but left out of help and errors")
{
    sdk::ArgSpec spec;
    spec.Positional("key", "Setting (see --keys)")
        .Choice({ "alpha", "beta", "gamma" })
        .HideChoices()
        .Placeholder("KEY");
    CHECK(Parsed(spec, { "beta" }).Get("key") == "beta");
    const std::string error = Failed(spec, { "delta" });
    CHECK(Contains(error, "'delta' is not a valid KEY"));
    CHECK_FALSE(Contains(error, "alpha"));
    const std::string help = shell::Help(spec, "pash test", "A test command");
    CHECK(Contains(help, "KEY"));
    CHECK_FALSE(Contains(help, "alpha"));
}

TEST_CASE("an option is given once unless it is repeatable")
{
    sdk::ArgSpec spec;
    spec.Option("name", "--name", "A name");
    spec.Option("tag", "-t,--tag", "Tags").Repeatable();

    Failed(spec, { "--name", "a", "--name", "b" });
    CHECK(Parsed(spec, { "-t", "a", "--tag", "b", "-tc" }).All("tag") == std::vector<std::string>{ "a", "b", "c" });
}

TEST_CASE("an option may take a range of values per occurrence")
{
    // gen --set [ENTRY] FIELD
    sdk::ArgSpec spec;
    spec.Option("set", "--set", "Store in [ENTRY] FIELD").Values(1, 2);
    spec.Flag("copy", "--copy", "Copy");

    CHECK(Parsed(spec, { "--set", "pw" }).All("set") == std::vector<std::string>{ "pw" });
    CHECK(Parsed(spec, { "--set", "/a", "pw", "--copy" }).All("set") == std::vector<std::string>{ "/a", "pw" });
    Failed(spec, { "--set", "/a", "pw", "extra" });
}

TEST_CASE("required positionals at the end take precedence")
{
    SUBCASE("mv SOURCE... GROUP")
    {
        sdk::ArgSpec spec;
        spec.Positional("sources", "").Many().Required();
        spec.Positional("group", "").Required();

        const sdk::Arguments args = Parsed(spec, { "a", "b", "c" });
        CHECK(args.All("sources") == std::vector<std::string>{ "a", "b" });
        CHECK(args.Get("group") == "c");
        Failed(spec, { "a" });
    }
    SUBCASE("set [ENTRY] FIELD [VALUE]")
    {
        sdk::ArgSpec spec;
        spec.Positional("entry", "").Kind(sdk::ValueKind::Entry);
        spec.Positional("field", "").Kind(sdk::ValueKind::Field).Required();
        spec.Positional("value", "");

        const sdk::Arguments one = Parsed(spec, { "pw" });
        CHECK_FALSE(one.Has("entry"));
        CHECK(one.Get("field") == "pw");

        const sdk::Arguments two = Parsed(spec, { "/e", "pw" });
        CHECK(two.Get("entry") == "/e");
        CHECK(two.Get("field") == "pw");
        CHECK_FALSE(two.Has("value"));

        const sdk::Arguments three = Parsed(spec, { "/e", "pw", "secret" });
        CHECK(three.Get("value") == "secret");
    }
}

TEST_CASE("inside a nested scope the scope gives the optional leading entry")
{
    sdk::ArgSpec spec;
    spec.Positional("entry", "Entry").Kind(sdk::ValueKind::Entry);
    spec.Positional("fields", "Fields").Kind(sdk::ValueKind::Field).Many();
    spec.Validate();

    // Outside a scope the first value is the entry.
    sdk::Arguments outside = Parsed(spec, { "password" });
    CHECK(outside.Get("entry") == "password");
    CHECK(outside.Count("fields") == 0);

    // Inside one, every value is a field.
    ParseResult inside = shell::Parse(spec, "pash test", "A test command", { "password", "user" },
                                      shell::ParseOptions{ .scoped = true });
    REQUIRE(inside.status == ParseResult::Status::Ok);
    CHECK_FALSE(inside.arguments.Has("entry"));
    CHECK(inside.arguments.All("fields") == std::vector<std::string>{ "password", "user" });

    // A required entry is not the scope's to give.
    sdk::ArgSpec required;
    required.Positional("entry", "Entry").Kind(sdk::ValueKind::Entry).Required();
    required.Positional("field", "Field").Kind(sdk::ValueKind::Field);
    required.Validate();
    ParseResult kept =
        shell::Parse(required, "pash test", "A test command", { "/a" }, shell::ParseOptions{ .scoped = true });
    REQUIRE(kept.status == ParseResult::Status::Ok);
    CHECK(kept.arguments.Get("entry") == "/a");
}

TEST_CASE("positional values are checked like option values")
{
    sdk::ArgSpec spec;
    spec.Positional("count", "How many").Integer(1, 3).Required();

    CHECK(Parsed(spec, { "2" }).Integer("count") == 2);
    CHECK(Contains(Failed(spec, { "5" }), "count: '5' is not between 1 and 3"));
    CHECK(Contains(Failed(spec, { "2", "3" }), "not expected: 3"));
}

TEST_CASE("options may follow positionals")
{
    sdk::ArgSpec spec;
    spec.Positional("entry", "Entry").Required();
    spec.Flag("show", "-s,--show", "Show");
    spec.Option("field", "-f", "Field").Repeatable();

    const sdk::Arguments args = Parsed(spec, { "/e", "-s", "-f", "a", "-f", "b" });
    CHECK(args.Get("entry") == "/e");
    CHECK(args.Flag("show"));
    CHECK(args.All("field") == std::vector<std::string>{ "a", "b" });
}

TEST_CASE("an exclusion involving a positional is checked")
{
    // set FIELD [VALUE | --stdin]
    sdk::ArgSpec spec;
    spec.Positional("field", "").Required();
    spec.Positional("value", "").Excludes("stdin");
    spec.Flag("stdin", "--stdin", "");

    CHECK(Parsed(spec, { "pw", "--stdin" }).Flag("stdin"));
    CHECK(Parsed(spec, { "pw", "v" }).Get("value") == "v");
    CHECK(Contains(Failed(spec, { "pw", "v", "--stdin" }), "value excludes stdin"));
}

TEST_CASE("excluded arguments cannot be combined")
{
    sdk::ArgSpec spec;
    spec.Flag("sensitive", "--sensitive", "").Excludes("plain");
    spec.Flag("plain", "--plain", "");

    CHECK(Parsed(spec, { "--plain" }).Flag("plain"));
    Failed(spec, { "--sensitive", "--plain" });

    // Help leaves the exclusions out; the parser enforces them all the same.
    spec.Positional("value", "").Excludes("plain");
    const std::string help = shell::Help(spec, "pash test", "A test command");
    CHECK(Contains(help, "--sensitive"));
    CHECK_FALSE(Contains(help, "Excludes"));
    Failed(spec, { "--plain", "x" });
}

TEST_CASE("subcommands")
{
    sdk::ArgSpec spec;
    spec.Flag("force", "-f", "Force");
    spec.RequireSubcommand();
    sdk::ArgSpec& rename = spec.Subcommand("rename", "Rename a field");
    rename.Positional("old", "").Required();
    rename.Positional("new", "").Required();
    sdk::ArgSpec& move = spec.Subcommand("move", "Move a field");
    move.Positional("field", "").Required();
    move.Option("to", "--to", "").Integer(1);

    const sdk::Arguments renamed = Parsed(spec, { "-f", "rename", "a", "b" });
    CHECK(renamed.Subcommand() == "rename");
    CHECK(renamed.Flag("force"));
    CHECK(renamed.Get("old") == "a");
    CHECK(renamed.Get("new") == "b");
    CHECK_FALSE(renamed.Has("field"));

    const sdk::Arguments moved = Parsed(spec, { "move", "pw", "--to", "2" });
    CHECK(moved.Subcommand() == "move");
    CHECK(moved.Integer("to") == 2);
    CHECK_FALSE(moved.Has("old"));

    // After `--`, values belong to the subcommand it was typed for, even when they look like options.
    const sdk::Arguments dashed = Parsed(spec, { "rename", "--", "-a", "-b" });
    CHECK(dashed.Get("old") == "-a");
    CHECK(dashed.Get("new") == "-b");
    const sdk::Arguments late = Parsed(spec, { "-f", "rename", "a", "--", "--help" });
    CHECK(late.Flag("force"));
    CHECK(late.Get("new") == "--help");
    Failed(spec, { "rename", "--", "a", "b", "c" }); // one too many all the same

    Failed(spec, {});                                                                 // a subcommand is required
    CHECK(Failed(spec, { "copy" }).find("'copy' is not a subcommand: choose ") == 0); // unknown, and what there is
    Failed(spec, { "rename", "a" });                                                  // missing positional
    Failed(spec, { "move", "pw", "--to" });                                           // missing value
}

TEST_CASE("an optional subcommand may be left out")
{
    sdk::ArgSpec spec;
    spec.Subcommand("list", "List");
    spec.Subcommand("add", "Add").Positional("file", "").Required();

    const sdk::Arguments none = Parsed(spec, {});
    CHECK(none.Subcommand().empty());
    CHECK(Parsed(spec, { "add", "f" }).Subcommand() == "add");
}

TEST_CASE("the rest is passed through untouched, unknown options included")
{
    sdk::ArgSpec spec;
    spec.Flag("dry-run", "--dry-run", "Only print");
    spec.Rest("args", "Arguments passed to git");

    CHECK(Parsed(spec, { "-C", "dir", "status", "--short" }).All("args") ==
          std::vector<std::string>{ "-C", "dir", "status", "--short" });
    CHECK(Parsed(spec, { "commit", "-m", "two words" }).All("args") ==
          std::vector<std::string>{ "commit", "-m", "two words" });

    // Options of the command itself still count before the rest starts.
    const sdk::Arguments dry = Parsed(spec, { "--dry-run", "log", "--dry-run" });
    CHECK(dry.Flag("dry-run"));
    CHECK(dry.All("args") == std::vector<std::string>{ "log", "--dry-run" });

    CHECK(Parsed(spec, {}).All("args").empty());
}

TEST_CASE("a required rest needs at least one argument")
{
    sdk::ArgSpec spec;
    spec.Rest("args", "Arguments").Required();
    Failed(spec, {});
    CHECK(Parsed(spec, { "x" }).Count("args") == 1);
}

TEST_CASE("--help returns the help of the selected command")
{
    sdk::ArgSpec spec;
    spec.Option("count", "-n,--count", "How many").Integer(1, 9).Default("1").Placeholder("N");
    spec.Option("secret", "--secret", "Not for users").Hidden();
    sdk::ArgSpec& sub = spec.Subcommand("show", "Show something");
    sub.Positional("entry", "Entry to show").Kind(sdk::ValueKind::Entry).Required();

    const ParseResult top = ParseWith(spec, { "--help" });
    REQUIRE(top.status == ParseResult::Status::Help);
    CHECK(Contains(top.text, "pash test"));
    CHECK(Contains(top.text, "A test command"));
    CHECK(Contains(top.text, "--count N:1..9 [1]"));
    CHECK(Contains(top.text, "show"));
    CHECK_FALSE(Contains(top.text, "--secret"));
    CHECK(top.text == shell::Help(spec, "pash test", "A test command"));

    const ParseResult nested = ParseWith(spec, { "show", "--help" });
    REQUIRE(nested.status == ParseResult::Status::Help);
    CHECK(Contains(nested.text, "pash test show"));
    CHECK(Contains(nested.text, "ENTRY"));
    CHECK(Contains(nested.text, "Show something"));
}

TEST_CASE("help shows the rest")
{
    sdk::ArgSpec spec;
    spec.Rest("args", "Arguments passed to git");

    const std::string text = shell::Help(spec, "pash git", "Run git");
    CHECK(Contains(text, "pash git [OPTIONS] [args...]"));
    CHECK(Contains(text, "args ARGS ..."));
    CHECK(Contains(text, "Arguments passed to git"));
    CHECK(Contains(text, "passed through"));

    // `--help` before the rest starts is the command's own.
    const ParseResult help = ParseWith(spec, { "--help" });
    REQUIRE(help.status == ParseResult::Status::Help);
    CHECK(help.text == shell::Help(spec, "pash test", "A test command"));
}

TEST_CASE("a command without arguments rejects any")
{
    const sdk::ArgSpec spec;
    CHECK(Parsed(spec, {}).Subcommands().empty());
    Failed(spec, { "extra" });
    Failed(spec, { "-x" });
}

TEST_CASE("help lists the settings a command reads, after its options")
{
    sdk::ArgSpec spec;
    spec.Flag("show", "-s,--show", "Show");
    spec.Setting("test.results",
                 "true or false. A description long enough that it has to wrap onto a second line "
                 "of its own",
                 "false");
    spec.Setting("test.a-rather-long-setting-name", "Short");
    spec.Subcommand("sub", "A subcommand");
    const std::string help = shell::Help(spec, "pash test", "A test command");
    CHECK(Contains(help, "\nSETTINGS (.pash.conf; change them with 'config'):\n"
                         "  test.results [false]            true or false. A description long enough that it has to\n"
                         "                                  wrap onto a second line of its own\n"
                         "  test.a-rather-long-setting-name\n"
                         "                                  Short\n"));
    CHECK(help.find("SETTINGS") > help.find("--show"));

    const ParseResult top = ParseWith(spec, { "--help" });
    REQUIRE(top.status == ParseResult::Status::Help);
    CHECK(top.text == help);
    // A subcommand's help is about the subcommand only.
    const ParseResult sub = ParseWith(spec, { "sub", "--help" });
    REQUIRE(sub.status == ParseResult::Status::Help);
    CHECK_FALSE(Contains(sub.text, "SETTINGS"));
}
