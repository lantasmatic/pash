// mkdir: create groups (ARCHITECTURE.md §12.2).

#include <pash/sdk/sdk.h>

#include <string>

namespace
{

using namespace pash;

class MkdirCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("groups", "Groups to create").Kind(sdk::ValueKind::Group).Many().Required();
        spec.Flag("parents", "-p,--parents",
                  "Also create the groups above them that are missing, and accept groups that exist");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        core::Vault& vault = ctx.EditVault();
        const bool parents = args.Flag("parents");
        for (const std::string& given : args.All("groups"))
        {
            const core::VaultPath path = session.Resolve(given);
            const core::Node* node = vault.Find(path);
            if (parents && node && node->IsGroup())
            {
                continue; // like mkdir -p
            }
            try
            {
                vault.CreateGroup(path, parents);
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
        .name = "mkdir",
        .summary = "Create groups",
        .category = std::string(sdk::category::Entries),
        .aliases = {},
        .access = sdk::Access::Write,
        .flags = sdk::CommandFlag::None,
    };
};

class MkdirPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "mkdir", PASH_VERSION, "Create groups" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    MkdirCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(MkdirPlugin)
