#include "FakeContext.h"

#include <pash/sdk/Access.h>
#include <pash/sdk/SimpleCommand.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace pash;

namespace
{

using sdk::test::FakeContext;

void DefineCount(sdk::ArgSpec& spec)
{
    spec.Option("count", "-n,--count", "How many").Integer().Default("1");
    spec.Positional("words", "Words").Many();
}

sdk::ExitCode PrintCounts(sdk::Context& ctx, const sdk::Arguments& args)
{
    ctx.GetConsole().Out() << args.Integer("count") << ':' << args.Count("words");
    return sdk::ExitCode::Ok;
}

sdk::CommandInfo MakeInfo(const char* name)
{
    return { .name = name, .summary = "Testing", .category = "Testing", .aliases = {} };
}

sdk::SimpleCommand MakeCommand(sdk::SimpleCommand::RequiredFn required = nullptr,
                               sdk::SimpleCommand::FlagsFn flags = nullptr)
{
    return sdk::SimpleCommand(
        {
            .name = "count",
            .summary = "Count words",
            .category = "Testing",
            .aliases = { "c" },
        },
        &DefineCount, &PrintCounts, required, flags);
}

/**
 * @brief The arguments of a command line, filled in by hand the way the host's parser would.
 */
sdk::Arguments MakeArguments(const sdk::Command& command, const std::vector<std::string>& words, const char* count)
{
    sdk::ArgSpec spec;
    command.Define(spec);
    spec.Validate();
    sdk::Arguments args(spec);
    if (count)
    {
        args.AddValue("count", count);
    }
    for (const std::string& word : words)
    {
        args.AddValue("words", word);
    }
    return args;
}

std::string Run(const sdk::Command& command, const sdk::Arguments& args)
{
    FakeContext context;
    REQUIRE(command.Run(context, args) == sdk::ExitCode::Ok);
    return context.Output();
}

} // namespace

TEST_CASE("SimpleCommand exposes its info unchanged")
{
    const auto command = MakeCommand();
    CHECK(command.Info().name == "count");
    CHECK(command.Info().aliases == std::vector<std::string>{ "c" });
    CHECK(command.Info().access == sdk::Access::None);
}

TEST_CASE("SimpleCommand declares its arguments through the define function")
{
    const auto command = MakeCommand();
    sdk::ArgSpec spec;
    command.Define(spec);

    REQUIRE(spec.Args().size() == 2);
    CHECK(spec.Find("count") != nullptr);
    CHECK(spec.Find("words") != nullptr);
}

TEST_CASE("SimpleCommand without a define function declares nothing")
{
    const sdk::SimpleCommand command(MakeInfo("noop"), nullptr, &PrintCounts);
    sdk::ArgSpec spec;
    command.Define(spec);
    CHECK(spec.Args().empty());
    CHECK(spec.Subcommands().empty());
}

TEST_CASE("SimpleCommand needs a run function")
{
    CHECK_THROWS_AS(sdk::SimpleCommand(MakeInfo("broken"), nullptr, nullptr), std::invalid_argument);
}

TEST_CASE("Run() receives the arguments, with defaults for what was not given")
{
    const auto command = MakeCommand();
    CHECK(Run(command, MakeArguments(command, { "a", "b" }, "5")) == "5:2");
    CHECK(Run(command, MakeArguments(command, {}, nullptr)) == "1:0");
}

TEST_CASE("Required() reflects the parsed arguments")
{
    const auto command = MakeCommand(
        [](const sdk::Arguments& args) { return args.Integer("count") > 1 ? sdk::Access::Write : sdk::Access::None; });

    CHECK(command.Required(MakeArguments(command, {}, "3")) == sdk::Access::Write);
    CHECK(command.Required(MakeArguments(command, {}, nullptr)) == sdk::Access::None);
}

TEST_CASE("Required() defaults to the declared access")
{
    const auto command = MakeCommand();
    CHECK(command.Required(MakeArguments(command, {}, "3")) == sdk::Access::None);
}

TEST_CASE("Flags() reflects the parsed arguments")
{
    const auto command = MakeCommand(nullptr, [](const sdk::Arguments& args) -> std::uint32_t {
        return args.Integer("count") > 1 ? sdk::CommandFlag::Destructive : sdk::CommandFlag::None;
    });

    CHECK(command.Flags(MakeArguments(command, {}, "3")) == sdk::CommandFlag::Destructive);
    CHECK(command.Flags(MakeArguments(command, {}, nullptr)) == sdk::CommandFlag::None);
}

TEST_CASE("Flags() adds nothing by default")
{
    const auto command = MakeCommand();
    CHECK(command.Flags(MakeArguments(command, {}, "3")) == sdk::CommandFlag::None);
}
