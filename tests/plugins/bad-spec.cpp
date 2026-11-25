// Declares an invalid argument spec, and a setting named after another plugin: the host must reject those commands
// with a warning and keep the plugin's other commands.

#include <pash/sdk/sdk.h>

#include <ostream>

namespace
{

using namespace pash;

void DefineBroken(sdk::ArgSpec& spec)
{
    spec.Positional("name", "A name");
    spec.Flag("name", "--name", "The same name again");
}

void DefineForeignSetting(sdk::ArgSpec& spec)
{
    spec.Setting("cat.results", "Not this plugin's to read");
}

sdk::ExitCode Print(sdk::Context& ctx, const sdk::Arguments&)
{
    ctx.GetConsole().Out() << "fine\n";
    return sdk::ExitCode::Ok;
}

class BadSpecPlugin final : public sdk::Plugin
{
public:
    BadSpecPlugin()
        : _broken(
              {
                  .name = "test-bad-spec",
                  .summary = "Must never be reachable",
                  .category = "Testing",
                  .aliases = {},
              },
              &DefineBroken, &Print),
          _foreign(
              {
                  .name = "test-foreign-setting",
                  .summary = "Must never be reachable",
                  .category = "Testing",
                  .aliases = {},
              },
              &DefineForeignSetting, &Print),
          _fine(
              {
                  .name = "test-fine",
                  .summary = "Registered next to a broken command",
                  .category = "Testing",
                  .aliases = {},
              },
              nullptr, &Print)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-bad-spec", "1.0.0", "Test plugin with an invalid argument spec" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_broken);
        registrar.Add(_foreign);
        registrar.Add(_fine);
    }

private:
    sdk::SimpleCommand _broken;
    sdk::SimpleCommand _foreign;
    sdk::SimpleCommand _fine;
};

} // namespace

PASH_EXPORT_PLUGIN(BadSpecPlugin)
