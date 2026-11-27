#include "Commands.h"
#include "Repo.h"

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace pash::plugins::git
{

sdk::ExitCode Init(sdk::Context& ctx, const sdk::Arguments& args)
{
    // Everything is checked before the directory changes.
    std::optional<std::string> url;
    if (const auto given = args.Get("url"))
    {
        url = CheckUrl(*given);
    }
    Repo repo(ctx);
    const std::string name = Quote(repo.Profile().name);
    if (repo.Exists())
    {
        throw sdk::Error(sdk::ExitCode::Error, "profile " + name + " is a git repository already",
                         "see it with: git status");
    }
    repo.RequireVault();

    std::vector<std::filesystem::path> created;
    try
    {
        // Created with -C alone: with GIT_WORK_TREE set, git would record the path in the repository.
        Git here(ctx, repo.Directory(), Scope::Directory, std::nullopt);
        here.Run({ .args = { "-c", "advice.defaultBranchName=false", "init", "-q" }, .out = sdk::ProcessStream::Null });

        git::Git& git = repo.Git();
        if (!git.Holds({ "config", "--get", "init.defaultBranch" }))
        {
            git.Run({ .args = { "symbolic-ref", "HEAD", "refs/heads/main" }, .out = sdk::ProcessStream::Null });
        }
        created = repo.WriteSetupFiles();
        (void)repo.CommitChanges(kFirstMessage);
        if (url)
        {
            git.Run({ .args = { "remote", "add", "--", std::string(kRemote), *url }, .out = sdk::ProcessStream::Null });
        }
    }
    catch (...)
    {
        // Leave the profile as it was, so that `git init` can be run again.
        RemoveTree(repo.Directory() / ".git");
        for (const std::filesystem::path& file : created)
        {
            std::error_code ignored;
            std::filesystem::remove(file, ignored);
        }
        throw;
    }

    Notice(ctx, "profile " + name + " is a git repository now, with the vault committed");
    if (url)
    {
        Notice(ctx, "share it on " + Quote(MaskUrl(*url)) + " with: git sync");
    }
    else
    {
        Notice(ctx, "commit later changes with: git commit; or share them on a remote: git remote URL, then git sync");
    }
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
