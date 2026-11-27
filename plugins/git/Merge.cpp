#include "Commands.h"
#include "Repo.h"

#include <pash/console/Text.h>
#include <pash/core/ThreeWayMerge.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>

namespace pash::plugins::git
{

namespace
{

std::span<const std::byte> Bytes(const std::string& text)
{
    return std::as_bytes(std::span(text.data(), text.size()));
}

/// A path as the shell shows it: a group with a slash after it.
std::string Shown(const core::VaultPath& path, core::NodeKind kind)
{
    const std::string text = path.ToString();
    return console::EscapeControls(kind == core::NodeKind::Group && text != "/" ? text + "/" : text);
}

/// What became of one path that was not simply taken, or nothing for those that were.
std::optional<std::string> Describe(const core::MergeNote& note, const std::string& remote)
{
    const std::string path = Shown(note.path, note.kind);
    switch (note.event)
    {
    case core::MergeEvent::Taken:
        return std::nullopt;
    case core::MergeEvent::Conflict:
        return path + ": changed on both sides; the version on " + remote + " is " +
               console::EscapeControls(note.copy ? note.copy->ToString() : std::string("?"));
    case core::MergeEvent::Restored:
        return path + ": removed here, but changed on " + remote + ": back from there";
    case core::MergeEvent::Kept:
        return path + (note.kind == core::NodeKind::Group
                           ? ": removed on " + remote + ", but it holds what changed here: kept"
                           : ": removed on " + remote + ", but changed here: kept");
    }
    return std::nullopt;
}

/**
 * @brief After the merged vault is saved: the merge commit, with this device's commit and the remote's as parents.
 * Plumbing only, so no hook runs and no file changes; the branch moves only if it is still where it was.
 */
void CommitMerge(Repo& repo, const std::string& head, const std::string& theirs, const std::string& message)
{
    try
    {
        (void)repo.WriteSetupFiles();
        (void)repo.Stage();
        std::string tree = repo.Git().Run({ .args = { "write-tree" } });
        while (!tree.empty() && (tree.back() == '\n' || tree.back() == '\r'))
        {
            tree.pop_back();
        }
        repo.MoveBranch(repo.MakeCommit(tree, { head, theirs }, message), head, message);
    }
    catch (const sdk::Error& e)
    {
        // Running the merge again merges nothing more, and makes the commit.
        throw sdk::Error(e.Code(),
                         std::string("the merged vault is saved, but the merge was not committed: ") + e.what(),
                         "run git merge again, then git sync");
    }
}

} // namespace

sdk::ExitCode Merge(sdk::Context& ctx, const sdk::Arguments&)
{
    // The repository outlives Run(): the commit is made once the host has saved the merged vault.
    const auto repo = std::make_shared<Repo>(ctx);
    const std::string branch = repo->RequireCommittable();
    const std::string ref = Repo::RemoteRef(branch);
    const std::string remote = Repo::RemoteName(branch);
    if (!repo->RemoteUrl())
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "profile " + Quote(repo->Profile().name) + " has no remote to merge with",
                         "set one with: git remote URL");
    }
    if (!repo->HasCommits() || !repo->HasCommit(ref))
    {
        throw sdk::Error(sdk::ExitCode::Error, "nothing to merge: " + remote + " was never fetched",
                         "fetch it with: git sync");
    }

    // What there is to merge, as of the last fetch: `git merge` itself never goes to the network.
    const bool related = repo->SharesHistory(ref);
    const Counts counts = repo->Compare(ref);
    if (related && counts.behind == 0)
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "nothing to merge: " + remote + " has nothing this device lacks (as of the last fetch)",
                         "share what changed here with: git sync");
    }
    if (related && counts.ahead == 0 && !repo->HasChanges())
    {
        throw sdk::Error(sdk::ExitCode::Error, "nothing to merge: only " + remote + " changed the vault",
                         "take its vault with: git sync");
    }

    git::Git& git = repo->Git();
    const std::string head = git.Query({ "rev-parse", "HEAD" });
    const std::string theirsCommit = git.Query({ "rev-parse", ref });
    const std::string theirsFile = repo->VaultIn(theirsCommit, remote);
    std::optional<std::string> baseFile;
    std::string baseLabel;
    if (related)
    {
        const std::string base = git.Query({ "merge-base", "HEAD", ref });
        baseLabel = "the last common version (" + base.substr(0, 7) + ")";
        baseFile = repo->VaultIfAnyIn(base, baseLabel);
    }

    // The versions, decrypted: the remote's first, since that is where a password is most likely asked for.
    const sdk::VaultCopy theirs = ctx.OpenVaultCopy(Bytes(theirsFile), remote);
    std::optional<sdk::VaultCopy> base;
    if (baseFile)
    {
        base = ctx.OpenVaultCopy(Bytes(*baseFile), baseLabel);
    }
    // A password changed on the remote would be undone without a word: the merge is saved under this device's key.
    // A remote that still has the last common version's salt changed nothing; this device did.
    const bool passwordChangedHere = base && base->header.salt == theirs.header.salt;
    if (!theirs.currentPassword && !passwordChangedHere)
    {
        throw sdk::Error(sdk::ExitCode::Error, "the master password was changed on " + remote,
                         "set the same here with: profile passwd; then run git merge again. Or take the vault of " +
                             remote + " as it is: git sync --take-remote");
    }

    const core::Vault empty;
    const core::MergeReport report = core::ThreeWayMerge(base ? base->vault : empty, theirs.vault, ctx.EditVault());

    std::string summary = "merged " + remote + ": " + Count(report.taken, "change") + " taken";
    if (report.conflicts > 0)
    {
        summary += ", " + Count(report.conflicts, "conflict");
    }
    Notice(ctx, summary);
    std::ostream& err = ctx.GetConsole().Err();
    for (const core::MergeNote& note : report.notes)
    {
        if (const std::optional<std::string> line = Describe(note, remote))
        {
            err << "  " << *line << '\n';
        }
    }
    Notice(ctx, report.conflicts > 0 ? "keep what you need of each copy; then share the merge with: git sync"
                                     : "share the merge with: git sync");

    const std::string message = "Merge " + remote;
    ctx.AfterSave([repo, head, theirsCommit, message] { CommitMerge(*repo, head, theirsCommit, message); });
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
