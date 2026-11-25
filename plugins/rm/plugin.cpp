// rm: remove groups and entries (ARCHITECTURE.md §12.2).

#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace
{

using namespace pash;

class RmCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("paths", "What to remove").Kind(sdk::ValueKind::Path).Many().Required();
        spec.Flag("recursive", "-r,--recursive", "Remove groups too, with everything in them");
        spec.Flag("force", "-f,--force", "Do not ask first, and skip paths that do not exist");
    }

    /**
     * @brief Asked first (CommandFlag::Destructive) unless -f: with -f the user has said yes already.
     */
    std::uint32_t Flags(const sdk::Arguments& args) const override
    {
        return args.Flag("force") ? sdk::CommandFlag::None : sdk::CommandFlag::Destructive;
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        core::Vault& vault = ctx.EditVault();
        const bool recursive = args.Flag("recursive");
        const bool force = args.Flag("force");

        // Check every path before removing anything.
        std::vector<core::VaultPath> targets;
        for (const std::string& given : args.All("paths"))
        {
            const core::VaultPath path = session.Resolve(given);
            if (path.IsRoot())
            {
                throw sdk::Error(sdk::ExitCode::Error, "the root group cannot be removed");
            }
            const core::Node* node = vault.Find(path);
            if (!node)
            {
                if (force)
                {
                    continue;
                }
                (void)vault.Get(path); // throws, saying what is missing
            }
            if (node->IsGroup() && !recursive)
            {
                throw sdk::Error(sdk::ExitCode::Error, "'" + path.ToString() + "' is a group",
                                 "add -r to remove it, and everything in it");
            }
            targets.push_back(path);
        }

        // A path inside another one goes with it; a path given twice goes once.
        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
        std::erase_if(targets, [&](const core::VaultPath& path) {
            return std::any_of(targets.begin(), targets.end(),
                               [&](const core::VaultPath& other) { return other.IsAncestorOf(path); });
        });
        for (const core::VaultPath& path : targets)
        {
            vault.Remove(path, true);
        }
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "rm",
        .summary = "Remove groups and entries; asks first, unless -f",
        .category = std::string(sdk::category::Entries),
        .aliases = { "remove" },
        .access = sdk::Access::Write,
        .flags = sdk::CommandFlag::None,
    };
};

class RmPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "rm", PASH_VERSION, "Remove groups and entries" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    RmCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(RmPlugin)
