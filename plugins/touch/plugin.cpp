// touch: create entries (ARCHITECTURE.md §12.2).

#include <pash/sdk/sdk.h>

#include <string>

namespace
{

using namespace pash;

class TouchCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("entries", "Entries to create").Kind(sdk::ValueKind::Entry).Many().Required();
        spec.Flag("parents", "-p,--parents", "Also create the groups above them that are missing");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        core::Vault& vault = ctx.EditVault();
        const bool parents = args.Flag("parents");
        for (const std::string& given : args.All("entries"))
        {
            const core::VaultPath path = session.Resolve(given);
            if (const core::Node* node = vault.Find(path))
            {
                if (node->IsEntry())
                {
                    continue; // there already: nothing to do, as with touch on a file
                }
                throw sdk::Error(sdk::ExitCode::Error, "'" + path.ToString() + "' is a group");
            }
            try
            {
                vault.CreateEntry(path, parents);
            }
            catch (const core::NotFound& e)
            {
                throw sdk::Error(sdk::ExitCode::Error, e.what(), "add -p to create the groups above it");
            }
        }
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "touch",
        .summary = "Create entries",
        .category = std::string(sdk::category::Entries),
        .aliases = {},
        .access = sdk::Access::Write,
        .flags = sdk::CommandFlag::None,
    };
};

class TouchPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "touch", PASH_VERSION, "Create entries" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    TouchCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(TouchPlugin)
