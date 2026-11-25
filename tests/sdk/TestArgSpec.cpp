#include <pash/sdk/ArgSpec.h>

#include <doctest/doctest.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace pash;
using sdk::ArgDef;
using sdk::ArgSpec;

namespace
{

/**
 * @brief The message Validate() throws, or empty if the spec is valid.
 */
std::string ValidationError(const ArgSpec& spec)
{
    try
    {
        spec.Validate();
        return {};
    }
    catch (const std::invalid_argument& e)
    {
        return e.what();
    }
}

bool Contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("switches are parsed into short and long names")
{
    ArgSpec spec;
    const ArgDef& def = spec.Flag("recursive", "-r, --recursive,-R", "Recurse").Def();

    CHECK(def.form == ArgDef::Form::Flag);
    CHECK(def.shortNames == std::vector<char>{ 'r', 'R' });
    CHECK(def.longNames == std::vector<std::string>{ "recursive" });
    CHECK(def.placeholder.empty());
    CHECK(ValidationError(spec).empty());
}

TEST_CASE("invalid switches and names are refused when declared")
{
    ArgSpec spec;
    CHECK_THROWS_AS(spec.Flag("x", "", "No switch"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("x", "x", "No dash"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("x", "-xy", "Two letters after one dash"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("x", "--", "Empty long name"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("x", "--Upper", "Upper-case long name"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("x", "-h", "Reserved"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("x", "--help", "Reserved"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Positional("Bad", "Upper case"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Positional("-bad", "Leading dash"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Positional("", "Empty"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Subcommand("Bad", "Upper case"), std::invalid_argument);
}

TEST_CASE("modifiers that do not apply to the kind of argument are refused")
{
    ArgSpec spec;
    CHECK_THROWS_AS(spec.Flag("a", "-a", "").Integer(), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("b", "-b", "").Required(), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("c", "-c", "").Default("1"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Flag("d", "-d", "").Placeholder("D"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("e", "-e", "").Many(), std::invalid_argument);
    CHECK_THROWS_AS(spec.Positional("f", "").Repeatable(), std::invalid_argument);
    CHECK_THROWS_AS(spec.Rest("g", "").Integer(), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("i", "-i", "").Values(0, 1), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("j", "-j", "").Values(3, 2), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("k", "-k", "").Integer(5, 1), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("l", "-l", "").Choice({}), std::invalid_argument);
    CHECK_THROWS_AS(spec.Option("m", "-m", "").Choice({ "on", "on" }), std::invalid_argument);
}

TEST_CASE("placeholders default to the kind, else to the name in upper case")
{
    ArgSpec spec;
    CHECK(spec.Positional("new-name", "").Def().placeholder == "NEW-NAME");
    CHECK(spec.Positional("target", "").Kind(sdk::ValueKind::Entry).Def().placeholder == "ENTRY");
    CHECK(spec.Option("depth", "-L", "").Placeholder("N").Kind(sdk::ValueKind::Text).Def().placeholder == "N");
    CHECK(spec.Option("into", "--into", "").Kind(sdk::ValueKind::Group).Kind(sdk::ValueKind::Path).Def().placeholder ==
          "PATH");
}

TEST_CASE("a declared argument keeps its modifiers after more arguments are declared")
{
    ArgSpec spec;
    sdk::ArgRef count = spec.Option("count", "-n", "");
    for (int i = 0; i < 50; ++i)
    {
        spec.Flag("flag-" + std::to_string(i), "--flag-" + std::to_string(i), "");
    }
    count.Integer(1, 9).Default("3");

    const ArgDef* def = spec.Find("count");
    REQUIRE(def != nullptr);
    CHECK(def->type == sdk::ValueType::Integer);
    CHECK(def->defaultValue == "3");
    CHECK(ValidationError(spec).empty());
}

TEST_CASE("names and switches are unique along the subcommand path")
{
    SUBCASE("same name twice")
    {
        ArgSpec spec;
        spec.Positional("name", "");
        spec.Flag("name", "--name", "");
        CHECK(Contains(ValidationError(spec), "declared twice"));
    }
    SUBCASE("same switch twice")
    {
        ArgSpec spec;
        spec.Flag("a", "-x", "");
        spec.Flag("b", "-x", "");
        CHECK(Contains(ValidationError(spec), "'-x' is already used by 'a'"));
    }
    SUBCASE("a subcommand reuses a parent's switch")
    {
        ArgSpec spec;
        spec.Flag("verbose", "-v,--verbose", "");
        spec.Subcommand("run", "").Flag("very", "--verbose", "");
        CHECK(Contains(ValidationError(spec), "'--verbose' is already used by 'verbose'"));
    }
    SUBCASE("sibling subcommands may reuse names")
    {
        ArgSpec spec;
        spec.Subcommand("get", "").Positional("key", "").Required();
        spec.Subcommand("set", "").Positional("key", "").Required();
        CHECK(ValidationError(spec).empty());
    }
    SUBCASE("sibling subcommands need distinct names")
    {
        ArgSpec spec;
        spec.Subcommand("get", "");
        spec.Subcommand("get", "");
        CHECK(Contains(ValidationError(spec), "subcommand 'get': declared twice"));
    }
}

TEST_CASE("positionals: at most one takes any number of values, and nothing optional follows it")
{
    SUBCASE("mv SOURCE... GROUP")
    {
        ArgSpec spec;
        spec.Positional("sources", "").Many().Required();
        spec.Positional("group", "").Required();
        CHECK(ValidationError(spec).empty());
    }
    SUBCASE("optional after unbounded")
    {
        ArgSpec spec;
        spec.Positional("sources", "").Many();
        spec.Positional("group", "");
        CHECK(Contains(ValidationError(spec), "unreachable"));
    }
    SUBCASE("two unbounded")
    {
        ArgSpec spec;
        spec.Positional("a", "").Many();
        spec.Positional("b", "").Many().Required();
        CHECK(Contains(ValidationError(spec), "only one positional"));
    }
}

TEST_CASE("the rest stands alone")
{
    SUBCASE("with options only")
    {
        ArgSpec spec;
        spec.Flag("dry-run", "--dry-run", "");
        spec.Rest("args", "");
        CHECK(ValidationError(spec).empty());
    }
    SUBCASE("with a positional")
    {
        ArgSpec spec;
        spec.Positional("first", "");
        spec.Rest("args", "");
        CHECK(Contains(ValidationError(spec), "rest cannot be combined"));
    }
    SUBCASE("twice")
    {
        ArgSpec spec;
        spec.Rest("a", "");
        spec.Rest("b", "");
        CHECK(Contains(ValidationError(spec), "more than once"));
    }
    SUBCASE("with subcommands")
    {
        ArgSpec spec;
        spec.Rest("args", "");
        spec.Subcommand("sub", "");
        CHECK(Contains(ValidationError(spec), "rest cannot be combined"));
    }
}

TEST_CASE("subcommands cannot be mixed with positionals, and a required subcommand must exist")
{
    ArgSpec mixed;
    mixed.Positional("entry", "");
    mixed.Subcommand("rename", "");
    CHECK(Contains(ValidationError(mixed), "positionals cannot be combined with subcommands"));

    ArgSpec none;
    none.RequireSubcommand();
    CHECK(Contains(ValidationError(none), "requires a subcommand"));
}

TEST_CASE("defaults must be valid for the type and are not combined with Required()")
{
    SUBCASE("integer in range")
    {
        ArgSpec spec;
        spec.Option("n", "-n", "").Integer(1, 9).Default("9");
        CHECK(ValidationError(spec).empty());
    }
    SUBCASE("integer out of range")
    {
        ArgSpec spec;
        spec.Option("n", "-n", "").Integer(1, 9).Default("10");
        CHECK(Contains(ValidationError(spec), "out of range"));
    }
    SUBCASE("not an integer")
    {
        ArgSpec spec;
        spec.Option("n", "-n", "").Default("ten").Integer();
        CHECK(Contains(ValidationError(spec), "not an integer"));
    }
    SUBCASE("choice")
    {
        ArgSpec spec;
        spec.Positional("state", "").Choice({ "on", "off" }).Default("maybe");
        CHECK(Contains(ValidationError(spec), "not one of the choices"));
    }
    SUBCASE("required with a default")
    {
        ArgSpec spec;
        spec.Option("n", "-n", "").Required().Default("1");
        CHECK(Contains(ValidationError(spec), "required argument cannot have a default"));
    }
}

TEST_CASE("exclusions refer to other arguments of the same spec")
{
    SUBCASE("valid")
    {
        ArgSpec spec;
        spec.Flag("sensitive", "--sensitive", "").Excludes("plain");
        spec.Flag("plain", "--plain", "");
        CHECK(ValidationError(spec).empty());
    }
    SUBCASE("unknown target")
    {
        ArgSpec spec;
        spec.Flag("sensitive", "--sensitive", "").Excludes("plain");
        CHECK(Contains(ValidationError(spec), "excludes 'plain'"));
    }
    SUBCASE("itself")
    {
        ArgSpec spec;
        spec.Flag("a", "-a", "").Excludes("a");
        CHECK(Contains(ValidationError(spec), "cannot exclude itself"));
    }
    SUBCASE("a parent's argument")
    {
        ArgSpec spec;
        spec.Flag("all", "-a", "");
        spec.Subcommand("list", "").Flag("one", "-1", "").Excludes("all");
        CHECK(Contains(ValidationError(spec), "not declared in the same spec"));
    }
}

TEST_CASE("the host reads the spec back")
{
    ArgSpec spec;
    spec.Flag("force", "-f", "Force");
    ArgSpec& rename = spec.Subcommand("rename", "Rename a field");
    rename.Positional("old", "Old name").Required();
    spec.RequireSubcommand();

    CHECK(spec.Name().empty());
    CHECK(spec.SubcommandRequired());
    REQUIRE(spec.Subcommands().size() == 1);
    CHECK(spec.FindSubcommand("rename") == &rename);
    CHECK(spec.FindSubcommand("move") == nullptr);
    CHECK(rename.Name() == "rename");
    CHECK(rename.Help() == "Rename a field");
    CHECK(rename.Find("old")->required);
    CHECK(spec.Find("old") == nullptr);
    CHECK(ValidationError(spec).empty());

    ArgSpec moved = std::move(spec);
    CHECK(moved.FindSubcommand("rename") == &rename); // subcommands are stable across moves
}

TEST_CASE("HideChoices() needs choices, and Integer() forgets it")
{
    sdk::ArgSpec spec;
    CHECK_THROWS_AS(spec.Option("a", "-a", "").HideChoices(), std::invalid_argument);
    sdk::ArgRef hidden = spec.Option("b", "-b", "").Choice({ "x", "y" }).HideChoices();
    CHECK(hidden.Def().choicesHidden);
    CHECK_FALSE(spec.Option("c", "-c", "").Choice({ "x" }).HideChoices().Integer().Def().choicesHidden);
    spec.Validate();
}

TEST_CASE("a command declares the settings it reads, on its own spec")
{
    sdk::ArgSpec spec;
    spec.Setting("cat.results", "Keep the values", "false").Setting("cat.wide-view", "Wider");
    CHECK_NOTHROW(spec.Validate());
    REQUIRE(spec.Settings().size() == 2);
    CHECK(spec.Settings()[0].key == "cat.results");
    CHECK(spec.Settings()[0].defaultValue == "false");
    CHECK(spec.Settings()[1].defaultValue.empty());

    CHECK_THROWS_AS(spec.Setting("results", "No plugin"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Setting("Cat.results", "Upper case"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Setting("cat..results", "Empty part"), std::invalid_argument);
    CHECK_THROWS_AS(spec.Setting("cat.results ", "A space"), std::invalid_argument);

    spec.Setting("cat.results", "Again");
    CHECK_THROWS_WITH_AS(spec.Validate(), doctest::Contains("declared twice"), std::invalid_argument);

    sdk::ArgSpec parent;
    parent.Subcommand("show", "Show").Setting("cat.show", "On a subcommand");
    CHECK_THROWS_WITH_AS(parent.Validate(), doctest::Contains("not on a subcommand"), std::invalid_argument);
}

TEST_CASE("a setting key is <plugin>.<name>")
{
    CHECK(sdk::IsSettingKey("cat.results"));
    CHECK(sdk::IsSettingKey("git.remote.url"));
    CHECK(sdk::IsSettingKey("my-plugin.x2"));
    CHECK_FALSE(sdk::IsSettingKey("cat"));
    CHECK_FALSE(sdk::IsSettingKey("cat."));
    CHECK_FALSE(sdk::IsSettingKey(".results"));
    CHECK_FALSE(sdk::IsSettingKey("cat.-x"));
    CHECK_FALSE(sdk::IsSettingKey("cat.Results"));
    CHECK_FALSE(sdk::IsSettingKey(""));
}
