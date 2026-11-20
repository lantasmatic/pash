// A well-behaved plugin: one command that exercises parsing, aliases and Invocation::Required().

#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cctype>
#include <ostream>
#include <string>
#include <vector>

namespace
{

using namespace pash;

struct EchoArgs
{
    std::vector<std::string> words;
    bool upper = false;
    bool write = false;
};

sdk::ExitCode Echo(sdk::Context& ctx, const EchoArgs& args)
{
    std::string line;
    for (const std::string& word : args.words)
    {
        if (!line.empty())
        {
            line += ' ';
        }
        line += word;
    }
    if (args.upper)
    {
        std::transform(line.begin(), line.end(), line.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    }
    ctx.GetConsole().Out() << line << '\n';
    return sdk::ExitCode::Ok;
}

class GoodPlugin final : public sdk::Plugin
{
public:
    GoodPlugin()
        : _echo(
              {
                  .name = "test-echo",
                  .summary = "Print the arguments (test plugin)",
                  .category = "Testing",
                  .aliases = { "te" },
              },
              [](CLI::App& app, EchoArgs& args) {
                  app.add_option("words", args.words, "Words to print");
                  app.add_flag("--upper", args.upper, "Print in upper case");
                  app.add_flag("--write", args.write, "Pretend to need write access");
              },
              &Echo, [](const EchoArgs& args) { return args.write ? sdk::Access::Write : sdk::Access::None; })
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-good", "1.0.0", "Test plugin that works" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_echo);
    }

private:
    sdk::SimpleCommand<EchoArgs> _echo;
};

} // namespace

PASH_EXPORT_PLUGIN(GoodPlugin)
