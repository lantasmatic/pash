// Commands that throw, to check that exceptions are caught by type across library boundaries (ARCHITECTURE.md §9.6).

#include <pash/sdk/sdk.h>

#include <stdexcept>

namespace
{

using namespace pash;

struct NoArgs
{
};

sdk::ExitCode ThrowCore(sdk::Context&, const NoArgs&)
{
    throw core::NotFound("no such entry '/missing'");
}

sdk::ExitCode ThrowSdk(sdk::Context&, const NoArgs&)
{
    throw sdk::Error(sdk::ExitCode::Busy, "the vault is busy", "try again later");
}

sdk::ExitCode ThrowStd(sdk::Context&, const NoArgs&)
{
    throw std::logic_error("boom");
}

sdk::CommandInfo MakeInfo(const char* name, const char* summary)
{
    return { .name = name, .summary = summary, .category = "Testing", .aliases = {} };
}

class ThrowsPlugin final : public sdk::Plugin
{
public:
    ThrowsPlugin()
        : _core(MakeInfo("test-throw-core", "Throw core::NotFound"), nullptr, &ThrowCore),
          _sdk(MakeInfo("test-throw-sdk", "Throw sdk::Error with a hint"), nullptr, &ThrowSdk),
          _std(MakeInfo("test-throw-std", "Throw std::logic_error"), nullptr, &ThrowStd)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-throws", "1.0.0", "Test plugin whose commands throw" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_core);
        registrar.Add(_sdk);
        registrar.Add(_std);
    }

private:
    sdk::SimpleCommand<NoArgs> _core;
    sdk::SimpleCommand<NoArgs> _sdk;
    sdk::SimpleCommand<NoArgs> _std;
};

} // namespace

PASH_EXPORT_PLUGIN(ThrowsPlugin)
