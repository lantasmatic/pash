#include "Commands.h"
#include "Repo.h"

#include <optional>
#include <string>
#include <vector>

namespace pash::plugins::git
{

namespace
{

void Push(Repo& repo, const std::string& branch, bool first)
{
    git::Git& git = repo.Git();
    std::vector<std::string> args = { "push", "--no-recurse-submodules" };
    if (git.Quiet())
    {
        args.emplace_back("-q");
    }
    if (first)
    {
        args.emplace_back("-u");
    }
    args.emplace_back(kRemote);
    args.push_back(branch);
    if (git.Try({ .args = args, .out = sdk::ProcessStream::Inherit }).exitCode != 0)
    {
        throw sdk::Error(sdk::ExitCode::Error, "git push failed",
                         "if " + Repo::RemoteName(branch) + " changed meanwhile, run git sync again");
    }
}

/// `git branch --set-upstream-to`, unless the branch tracks one already: for the user's own git.
void Track(Repo& repo, const std::string& branch)
{
    git::Git& git = repo.Git();
    if (!git.Holds({ "rev-parse", "--abbrev-ref", "--symbolic-full-name", branch + "@{upstream}" }))
    {
        git.Run({ .args = { "branch", "-q", "--set-upstream-to=" + Repo::RemoteName(branch), branch },
                  .out = sdk::ProcessStream::Null });
    }
}

/**
 * @brief Make a merge commit of HEAD and the remote's commit with the files of one of them, and move the branch to
 * it: both histories stay, the vault comes from one side. No hook runs.
 */
void Join(Repo& repo, const std::string& head, const std::string& theirs, bool takeTheirs, const std::string& message)
{
    git::Git& git = repo.Git();
    const std::string tree = (takeTheirs ? theirs : head) + "^{tree}";
    std::string commit =
        git.Run({ .args = { "commit-tree", tree, "-p", head, "-p", theirs, "-m", message }, .commits = true });
    while (!commit.empty() && (commit.back() == '\n' || commit.back() == '\r'))
    {
        commit.pop_back();
    }
    if (takeTheirs)
    {
        // From HEAD's files to the merge's: files the remote removed go too, which `checkout -- PATHS` would miss.
        git.Run({ .args = { "read-tree", "-m", "-u", head, commit }, .out = sdk::ProcessStream::Null });
    }
    // Only if the branch is still where it was.
    git.Run({ .args = { "update-ref", "-m", "pash: " + message, "HEAD", commit, head },
              .out = sdk::ProcessStream::Null,
              .commits = true });
}

} // namespace

sdk::ExitCode Sync(sdk::Context& ctx, const sdk::Arguments& args)
{
    Repo repo(ctx);
    repo.Require();
    repo.RequireVault();
    const std::string name = Quote(repo.Profile().name);
    if (const std::optional<std::string> operation = repo.UnfinishedOperation())
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         *operation + " started with git itself is not finished in profile " + name,
                         "finish it or abort it with git, in " + Quote(PathText(repo.Directory())));
    }
    const std::string branch = repo.Branch();
    if (!repo.RemoteUrl())
    {
        throw sdk::Error(sdk::ExitCode::Error, "profile " + name + " has no remote to sync with",
                         "set one with: git remote URL");
    }
    git::Git& git = repo.Git();
    const bool keepLocal = args.Flag("keep-local");
    const bool takeRemote = args.Flag("take-remote");

    // 1. This device's changes.
    (void)repo.WriteSetupFiles();
    const bool hadCommits = repo.HasCommits();
    const auto message = args.Get("message");
    if (repo.CommitChanges(message ? *message : (hadCommits ? kUpdateMessage : kFirstMessage)))
    {
        Notice(ctx, "committed the changes to the vault");
    }

    // 2. The remote's.
    std::vector<std::string> fetch = { "fetch", "--no-recurse-submodules" };
    if (git.Quiet())
    {
        fetch.emplace_back("-q");
    }
    fetch.emplace_back(kRemote);
    git.Run({ .args = fetch, .out = sdk::ProcessStream::Inherit });

    const std::string ref = Repo::RemoteRef(branch);
    const std::string remote = Repo::RemoteName(branch);
    if (!repo.HasCommit(ref))
    {
        if (keepLocal || takeRemote)
        {
            throw sdk::Error(sdk::ExitCode::Error, remote + " does not exist yet, so there is no side to choose",
                             "share the vault with: git sync");
        }
        Push(repo, branch, true);
        Notice(ctx, "shared the vault on " + remote);
        return sdk::ExitCode::Ok;
    }
    Track(repo, branch);

    // 3. Bring them together.
    const bool related = repo.SharesHistory(ref);
    const Counts counts = repo.Compare(ref);
    const bool diverged = !related || (counts.ahead > 0 && counts.behind > 0);
    if (keepLocal || takeRemote)
    {
        if (!diverged)
        {
            throw sdk::Error(sdk::ExitCode::Error,
                             "the vault did not change both here and on " + remote + ", so there is no side to choose",
                             "sync without --keep-local and --take-remote");
        }
        const std::string head = git.Query({ "rev-parse", "HEAD" });
        const std::string theirs = git.Query({ "rev-parse", ref });
        if (keepLocal)
        {
            Join(repo, head, theirs, false, "Keep this device's vault over " + remote);
            Push(repo, branch, false);
            Notice(ctx, "kept this device's vault on " + remote + "; the other one stays in the history");
        }
        else
        {
            repo.CheckVaultIn(theirs, remote);
            repo.BackUpVault();
            Join(repo, head, theirs, true, "Take the vault from " + remote);
            Push(repo, branch, false);
            Notice(ctx, "took the vault from " + remote + "; this device's stays in the history");
        }
        return sdk::ExitCode::Ok;
    }
    if (!related)
    {
        throw sdk::Error(sdk::ExitCode::Error, remote + " holds another vault, with a history of its own",
                         "to put this vault there instead: git sync --keep-local");
    }
    if (diverged)
    {
        throw sdk::Error(sdk::ExitCode::Error, "the vault changed both here and on " + remote + " since the last sync",
                         "merge the two with: git merge; or keep one side with: git sync --keep-local, or "
                         "git sync --take-remote");
    }
    if (counts.ahead > 0)
    {
        Push(repo, branch, false);
        Notice(ctx, "pushed " + Count(counts.ahead, "commit") + " to " + remote);
    }
    else if (counts.behind > 0)
    {
        repo.CheckVaultIn(ref, remote);
        const bool changed = repo.BlobId("HEAD", kVaultName) != repo.BlobId(ref, kVaultName);
        repo.BackUpVault();
        git.Run({ .args = { "merge", "--ff-only", "-q", ref }, .out = sdk::ProcessStream::Null, .commits = true });
        Notice(ctx,
               "pulled " + Count(counts.behind, "commit") + " from " + remote + (changed ? "; the vault changed" : ""));
    }
    else
    {
        Notice(ctx, "up to date with " + remote);
    }
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
