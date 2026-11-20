#include <pash/sdk/Context.h>
#include <pash/sdk/SimpleCommand.h>

#include <doctest/doctest.h>

#include <memory>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

using namespace pash;

namespace
{

class FakeContext final : public sdk::Context
{
public:
    FakeContext() : _console(_out, _err, false)
    {
    }

    sdk::Access Granted() const override
    {
        return sdk::Access::None;
    }

    console::Console& GetConsole() override
    {
        return _console;
    }

    std::string Output() const
    {
        return _out.str();
    }

private:
    std::ostringstream _out;
    std::ostringstream _err;
    console::Console _console;
};

struct CountArgs
{
    int count = 1;
    std::vector<std::string> words;
};

sdk::ExitCode PrintCounts(sdk::Context& ctx, const CountArgs& args)
{
    ctx.GetConsole().Out() << args.count << ':' << args.words.size();
    return sdk::ExitCode::Ok;
}

sdk::SimpleCommand<CountArgs> MakeCommand(sdk::SimpleCommand<CountArgs>::RequiredFn required = nullptr)
{
    return sdk::SimpleCommand<CountArgs>(
        {
            .name = "count",
            .summary = "Count words",
            .category = "Testing",
            .aliases = { "c" },
        },
        [](CLI::App& app, CountArgs& args) {
            app.add_option("-n,--count", args.count);
            app.add_option("words", args.words);
        },
        &PrintCounts, required);
}

/**
 * @brief Define and parse one invocation the way the dispatcher does, then run it.
 */
std::string Dispatch(const sdk::Command& command, std::vector<std::string> args)
{
    std::unique_ptr<sdk::Invocation> invocation = command.NewInvocation();
    CLI::App app;
    invocation->Define(app);
    std::vector<std::string> reversed(args.rbegin(), args.rend());
    app.parse(reversed);

    FakeContext context;
    REQUIRE(invocation->Run(context) == sdk::ExitCode::Ok);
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

TEST_CASE("every invocation starts from fresh arguments")
{
    const auto command = MakeCommand();

    CHECK(Dispatch(command, { "-n", "5", "a", "b" }) == "5:2");
    // A REPL dispatching the same command again must not see the values of the previous line (ARCHITECTURE.md §9.9).
    CHECK(Dispatch(command, {}) == "1:0");
}

TEST_CASE("Required() reflects the parsed arguments")
{
    const auto command =
        MakeCommand([](const CountArgs& args) { return args.count > 1 ? sdk::Access::Write : sdk::Access::None; });

    std::unique_ptr<sdk::Invocation> invocation = command.NewInvocation();
    CLI::App app;
    invocation->Define(app);
    std::vector<std::string> reversed{ "3", "-n" };
    app.parse(reversed);

    CHECK(invocation->Required() == sdk::Access::Write);
}

TEST_CASE("Required() defaults to the declared access")
{
    const auto command = MakeCommand();
    CHECK(command.NewInvocation()->Required() == sdk::Access::None);
}
