// git: share the encrypted vault through a git remote (ARCHITECTURE.md §12.2).

#include <pash/sdk/sdk.h>

#include "Commands.h"
#include "Git.h"

#include <cstdint>
#include <string>

namespace
{

using namespace pash;
namespace git = pash::plugins::git;

/**
 * @brief `git SUBCOMMAND`. Only these subcommands exist; git's own are not passed through.
 * @details Each works on the encrypted files and needs a profile, but never the master password, and says through
 * Flags() whether it takes the exclusive lock.
 */
class GitCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.RequireSubcommand();
        spec.Setting(std::string(git::kProgramSetting),
                     "The git program: a name looked up in PATH, or an absolute path", "git", &git::CheckProgram);

        sdk::ArgSpec& init = spec.Subcommand("init", "Make the profile a git repository, and commit the vault");
        init.Positional("url", "The remote to share the vault on, such as git@example.com:me/vault.git")
            .Placeholder("URL");

        sdk::ArgSpec& clone =
            spec.Subcommand("clone", "Make a new profile of a vault shared on a remote, as on another device");
        clone.Positional("url", "The remote the vault is shared on").Placeholder("URL").Required();
        clone.Positional("profile", "The new profile's name; by default the URL's last part, without .git")
            .Kind(sdk::ValueKind::Profile);

        sdk::ArgSpec& remote =
            spec.Subcommand("remote", "Show the remote the vault is shared on, set it, or remove it");
        remote.Positional("url", "The remote's new URL").Placeholder("URL");
        remote.Flag("remove", "--remove", "Remove the remote").Excludes("url");

        spec.Subcommand("status", "Show whether the vault changed, and what is left to sync as of the last fetch");

        sdk::ArgSpec& log = spec.Subcommand("log", "Show the vault's history");
        log.Option("count", "-n,--count", "How many commits to show").Integer(1, 1000).Default("10").Placeholder("N");

        sdk::ArgSpec& commit = spec.Subcommand("commit", "Commit the vault's changes, without a remote");
        commit.Option("message", "-m,--message", "The commit message. A remote would get it too: leave entry names out")
            .Placeholder("TEXT");

        sdk::ArgSpec& sync =
            spec.Subcommand("sync", "Commit the vault's changes, then pull the remote's and push them");
        sync.Option("message", "-m,--message",
                    "The message of the commit of this device's changes. The remote gets it too: leave entry names "
                    "out")
            .Placeholder("TEXT");
        sync.Flag("keep-local", "--keep-local",
                  "When the vault changed on both sides: keep this device's, and push it. The other stays in the "
                  "history")
            .Excludes("take-remote");
        sync.Flag("take-remote", "--take-remote",
                  "When the vault changed on both sides: take the remote's. This device's stays in the history");

        spec.Subcommand("merge", "Merge the remote's vault into this one, entry by entry, as of the last fetch: when "
                                 "both changed it. Asks for the master password");
    }

    sdk::Access Required(const sdk::Arguments& args) const override
    {
        // A clone makes a profile, so there is none to resolve yet; a merge opens the vault and changes it.
        const std::string sub(args.Subcommand());
        if (sub == "clone")
        {
            return sdk::Access::None;
        }
        return sub == "merge" ? sdk::Access::Write : sdk::Access::Profile;
    }

    std::uint32_t Flags(const sdk::Arguments& args) const override
    {
        // Commands that only read take the shared lock, so they can run beside each other.
        const std::string sub(args.Subcommand());
        if (sub == "init" || sub == "commit" || (sub == "remote" && (args.Has("url") || args.Flag("remove"))))
        {
            return sdk::CommandFlag::ModifiesFiles;
        }
        if (sub == "sync")
        {
            const bool chooses = args.Flag("keep-local") || args.Flag("take-remote");
            return sdk::CommandFlag::ModifiesFiles | (chooses ? sdk::CommandFlag::Destructive : sdk::CommandFlag::None);
        }
        return sdk::CommandFlag::None;
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        const std::string sub(args.Subcommand());
        if (sub == "init")
        {
            return git::Init(ctx, args);
        }
        if (sub == "clone")
        {
            return git::Clone(ctx, args);
        }
        if (sub == "remote")
        {
            return git::Remote(ctx, args);
        }
        if (sub == "status")
        {
            return git::Status(ctx, args);
        }
        if (sub == "log")
        {
            return git::Log(ctx, args);
        }
        if (sub == "commit")
        {
            return git::Commit(ctx, args);
        }
        if (sub == "merge")
        {
            return git::Merge(ctx, args);
        }
        return git::Sync(ctx, args);
    }

private:
    sdk::CommandInfo _info{
        .name = "git",
        .summary = "Share the vault through a git remote",
        .category = "Sync",
        .aliases = {},
        .access = sdk::Access::None, // each subcommand raises it: Required()
        .flags = sdk::CommandFlag::None,
    };
};

class GitPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "git", PASH_VERSION, "Git sync of the encrypted vault" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    GitCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(GitPlugin)
