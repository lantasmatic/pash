#include "Commands.h"
#include "Repo.h"

#include <pash/sdk/sdk.h>

#include <optional>
#include <string>

namespace pash::plugins::git
{

namespace
{

/// How far apart this device and the remote are, in words.
std::string SyncState(Repo& repo, const std::optional<std::string>& branch)
{
    if (!repo.RemoteUrl())
    {
        return "no remote: set one with git remote URL";
    }
    if (!branch || !repo.HasCommits())
    {
        return "nothing to compare";
    }
    const std::string ref = Repo::RemoteRef(*branch);
    if (!repo.HasCommit(ref))
    {
        return "not shared yet: git sync shares it";
    }
    const Counts counts = repo.Compare(ref);
    std::string state;
    if (counts.ahead == 0 && counts.behind == 0)
    {
        state = "up to date";
    }
    else if (counts.behind == 0)
    {
        state = Count(counts.ahead, "commit") + " to push";
    }
    else if (counts.ahead == 0)
    {
        state = Count(counts.behind, "commit") + " to pull";
    }
    else
    {
        return Count(counts.ahead, "commit") + " to push and " + std::to_string(counts.behind) +
               " to pull (as of the last fetch): git merge brings them together";
    }
    return state + " (as of the last fetch)";
}

} // namespace

sdk::ExitCode Status(sdk::Context& ctx, const sdk::Arguments&)
{
    Repo repo(ctx);
    repo.Require();

    const std::optional<std::string> branch = repo.CurrentBranch();
    const std::optional<std::string> url = repo.RemoteUrl();

    console::Table table;
    table.AddRow({ "branch", branch ? *branch : "none: HEAD is detached" });
    const std::string remote = url ? MaskUrl(*url) : "none";
    const auto style = console::FindUrl(remote).position == 0 ? console::styles::Link : console::Style{};
    table.AddRow({ "remote", console::Cell{ remote, style } });
    table.AddRow({ "vault", repo.HasChanges() ? "changed since the last commit" : "committed" });
    table.AddRow({ "sync", SyncState(repo, branch) });
    if (const std::optional<std::string> operation = repo.UnfinishedOperation())
    {
        table.AddRow({ "unfinished", *operation + ", started with git itself" });
    }
    table.Print(ctx.GetConsole().Out());
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
