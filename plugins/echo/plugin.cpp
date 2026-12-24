// echo: print its arguments, after the shell expanded $N and $NAME in them (ARCHITECTURE.md §4.7).

#include <pash/sdk/sdk.h>

#include <ostream>
#include <string>

namespace
{

using namespace pash;

class EchoCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Flag("no-newline", "-n", "No line break at the end");
        spec.Positional("words", "What to print, separated by single spaces").Placeholder("TEXT").Many();
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        std::ostream& out = ctx.GetConsole().Out();
        bool first = true;
        for (const std::string& word : args.All("words"))
        {
            out << (first ? "" : " ") << console::LinkedText{ word };
            first = false;
        }
        if (!args.Flag("no-newline"))
        {
            out << '\n';
        }
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "echo",
        .summary = "Print the arguments",
        .category = std::string(sdk::category::Shell),
        .aliases = {},
        .access = sdk::Access::None,
        .flags = sdk::CommandFlag::None,
    };
};

class EchoPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "echo", PASH_VERSION, "Print the arguments" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    EchoCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(EchoPlugin)
