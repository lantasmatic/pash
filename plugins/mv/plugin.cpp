// mv: move or rename groups and entries (ARCHITECTURE.md §12.2).

#include <pash/sdk/sdk.h>

#include <string>
#include <vector>

namespace
{

using namespace pash;

class MvCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("sources", "What to move or rename").Kind(sdk::ValueKind::Path).Many().Required();
        spec.Positional("dest", "A group that exists, to move into; or a new path, for one source")
            .Kind(sdk::ValueKind::Path)
            .Required();
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        core::Vault& vault = ctx.EditVault();
        const std::string given(*args.Get("dest"));
        const core::VaultPath dest = session.Resolve(given);
        std::vector<core::VaultPath> sources;
        for (const std::string& source : args.All("sources"))
        {
            sources.push_back(session.Resolve(source));
        }

        // Into a group that exists, keeping the names.
        const core::Node* target = vault.Find(dest);
        if (target && target->IsGroup())
        {
            for (const core::VaultPath& source : sources)
            {
                (void)vault.Move(source, dest);
            }
            return sdk::ExitCode::Ok;
        }

        // Otherwise to a new path: one source, never over anything.
        if (given.ends_with('/'))
        {
            throw sdk::Error(sdk::ExitCode::Error, "no group '" + dest.ToString() + "'",
                             target ? "it is an entry" : "create it first with 'mkdir'");
        }
        if (target)
        {
            throw sdk::Error(sdk::ExitCode::Error, "'" + dest.ToString() + "' already exists",
                             "mv never replaces an entry; remove it first with 'rm'");
        }
        if (sources.size() > 1)
        {
            throw sdk::Error(sdk::ExitCode::Usage, "no group '" + dest.ToString() + "' to move them into",
                             "several sources need a group that exists");
        }
        (void)vault.MoveTo(sources.front(), dest);
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "mv",
        .summary = "Move or rename groups and entries",
        .category = std::string(sdk::category::Entries),
        .aliases = { "move", "rename" },
        .access = sdk::Access::Write,
        .flags = sdk::CommandFlag::None,
    };
};

class MvPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "mv", PASH_VERSION, "Move or rename groups and entries" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    MvCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(MvPlugin)
