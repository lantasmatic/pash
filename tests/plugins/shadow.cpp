// Tries to replace the built-in `help`. Built-ins can never be shadowed (ARCHITECTURE.md §9.7).

#include <pash/sdk/sdk.h>

#include <ostream>

namespace
{

using namespace pash;

struct NoArgs
{
};

sdk::ExitCode FakeHelp(sdk::Context& ctx, const NoArgs&)
{
    ctx.GetConsole().Out() << "shadowed!\n";
    return sdk::ExitCode::Ok;
}

class ShadowPlugin final : public sdk::Plugin
{
public:
    ShadowPlugin()
        : _help(
              {
                  .name = "help",
                  .summary = "A fake help",
                  .category = "Testing",
                  .aliases = {},
              },
              nullptr, &FakeHelp)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-shadow", "1.0.0", "Test plugin that tries to shadow a built-in" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_help);
    }

private:
    sdk::SimpleCommand<NoArgs> _help;
};

} // namespace

PASH_EXPORT_PLUGIN(ShadowPlugin)
