// Registers one command, then throws: the host must disable only this plugin and forget the command it already added.

#include <pash/sdk/sdk.h>

#include <stdexcept>

namespace
{

using namespace pash;

struct NoArgs
{
};

sdk::ExitCode Run(sdk::Context&, const NoArgs&)
{
    return sdk::ExitCode::Ok;
}

class BadRegisterPlugin final : public sdk::Plugin
{
public:
    BadRegisterPlugin()
        : _command(
              {
                  .name = "test-half-registered",
                  .summary = "Must never be reachable",
                  .category = "Testing",
                  .aliases = {},
              },
              nullptr, &Run)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-bad-register", "1.0.0", "Test plugin whose Register() throws" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
        throw std::runtime_error("deliberate failure");
    }

private:
    sdk::SimpleCommand<NoArgs> _command;
};

} // namespace

PASH_EXPORT_PLUGIN(BadRegisterPlugin)
