/**
 * @file Repo.h
 * @brief The profile's repository, and what pash keeps in it (ARCHITECTURE.md §11.1, §12.2).
 */

#pragma once

#include "Git.h"

#include <pash/sdk/sdk.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::plugins::git
{

/// The one remote pash uses.
inline constexpr std::string_view kRemote = "origin";

/// The vault file, as git names it in the repository.
inline constexpr std::string_view kVaultName = "pash.db";

/// Default commit messages. They never name an entry: the remote may be a host nobody should learn the vault's
/// layout from.
inline constexpr std::string_view kFirstMessage = "Add the vault";
inline constexpr std::string_view kUpdateMessage = "Update the vault";

/**
 * @brief Ahead and behind, as `git rev-list --left-right --count` counts them.
 */
struct Counts
{
    std::size_t ahead = 0;  ///< commits here that the remote does not have
    std::size_t behind = 0; ///< commits on the remote that are not here
};

/**
 * @brief The current profile's directory as a repository.
 */
class Repo
{
public:
    /**
     * @throws sdk::Error If git cannot be found.
     */
    explicit Repo(sdk::Context& ctx);

    /**
     * @brief Another profile's directory: one being cloned, which is no profile yet.
     */
    Repo(sdk::Context& ctx, sdk::ProfileInfo profile);

    sdk::Context& Context() noexcept
    {
        return _ctx;
    }

    const sdk::ProfileInfo& Profile() const noexcept
    {
        return _profile;
    }

    const std::filesystem::path& Directory() const noexcept
    {
        return _profile.directory;
    }

    git::Git& Git() noexcept
    {
        return _git;
    }

    /// Whether `.git` is there at all, as anything.
    bool Exists() const;

    /**
     * @brief Check that the profile is a repository of its own: `.git` must be a directory, not a link or a file
     * pointing elsewhere.
     * @throws sdk::Error Otherwise, with a hint to run `git init`.
     */
    void Require() const;

    /**
     * @brief Check that the vault file is there: committing its absence would delete it on every device.
     */
    void RequireVault() const;

    /**
     * @brief Check that this device's changes can be committed: a repository of its own, the vault, no merge or
     * rebase someone left unfinished with git itself, and HEAD on a branch.
     * @return The branch.
     */
    std::string RequireCommittable();

    /// The branch HEAD is on, or nothing if HEAD is detached.
    std::optional<std::string> CurrentBranch();

    /// The branch HEAD is on. @throws sdk::Error if HEAD is detached.
    std::string Branch();

    /// Whether HEAD has a commit yet.
    bool HasCommits();

    /// A merge, rebase, cherry-pick or revert someone started with git itself, or nothing.
    std::optional<std::string> UnfinishedOperation() const;

    /// The URL of `origin`, or nothing.
    std::optional<std::string> RemoteUrl();

    /// `refs/remotes/origin/BRANCH`, as of the last fetch.
    static std::string RemoteRef(std::string_view branch);

    /// "origin/BRANCH", for messages.
    static std::string RemoteName(std::string_view branch);

    /// Whether a ref names a commit.
    bool HasCommit(const std::string& ref);

    /// Commits on each side of `ref`.
    Counts Compare(const std::string& ref);

    /// Whether HEAD and `ref` have a commit in common.
    bool SharesHistory(const std::string& ref);

    /// The blob id of a file in a commit, or nothing if the commit has no such file.
    std::optional<std::string> BlobId(const std::string& commit, std::string_view path);

    /**
     * @brief Check that the vault file in a commit is a pash vault, before it reaches the working tree.
     * @param commit The commit whose vault file is checked.
     * @param label How messages name the commit, such as "origin/main".
     * @throws sdk::Error If it is missing, too large or not a vault this version can read.
     */
    void CheckVaultIn(const std::string& commit, std::string_view label);

    /// The vault file in a commit, checked as CheckVaultIn() does it.
    std::string VaultIn(const std::string& commit, std::string_view label);

    /// The same, or nothing if the commit has no vault file.
    std::optional<std::string> VaultIfAnyIn(const std::string& commit, std::string_view label);

    /**
     * @brief Copy pash.db to pash.db.bak, atomically: git replaces files in place, and this keeps the version before.
     */
    void BackUpVault() const;

    /**
     * @brief Write `.gitignore` and `.gitattributes` if they are missing, and `.git/info/attributes` (never shared,
     * and stronger than a `.gitattributes` from a remote) if it differs.
     * @return The files it created in the working tree.
     */
    std::vector<std::filesystem::path> WriteSetupFiles() const;

    /// Write `.git/info/attributes` if it differs: what a clone needs before its first checkout.
    void WriteInfoAttributes() const;

    /// The paths git keeps: pash.db, archive/, .gitignore, .gitattributes, as far as they exist or are tracked.
    std::vector<std::string> TrackedPaths();

    /// Whether any of them changed since the last commit.
    bool HasChanges();

    /**
     * @brief Commit what changed in the tracked paths.
     * @return Whether there was anything to commit.
     */
    bool CommitChanges(std::string_view message);

    /// Stage the tracked paths, as they are in the directory. @return False if there are none.
    bool Stage();

    /**
     * @brief A commit of a tree with these parents, made with plumbing: no hook runs, and the branch does not move.
     * @return Its id.
     */
    std::string MakeCommit(const std::string& tree, const std::vector<std::string>& parents,
                           const std::string& message);

    /// Move the branch from one commit to another, only if it is still on the first; `why` goes in the reflog.
    void MoveBranch(const std::string& commit, const std::string& from, const std::string& why);

    /**
     * @brief This device's changes, as `git commit` and `git sync` commit them: the setup files put back if they are
     * missing, then everything, with the message given or a default one.
     * @return Whether there was anything to commit.
     */
    bool Commit(std::optional<std::string_view> message);

private:
    sdk::Context& _ctx;
    sdk::ProfileInfo _profile;
    git::Git _git;
};

/**
 * @brief Check a remote URL before git sees it, and make a local path absolute, so it means the same wherever pash
 * runs.
 * @throws sdk::Error With ExitCode::Usage for an empty URL, one starting with '-', control characters, or the `ext::`
 * and `fd::` transports, which run commands.
 */
std::string CheckUrl(std::string_view url);

/**
 * @brief A URL as it may be shown: the credentials of `https://user:token@host/…` become `***`.
 */
std::string MaskUrl(std::string_view url);

/**
 * @brief "1 commit", "2 commits".
 */
std::string Count(std::size_t n, std::string_view noun);

/**
 * @brief A name in quotes, its control characters escaped.
 */
std::string Quote(std::string_view text);

/**
 * @brief Say what was done, on stderr after "pash:", as other commands do.
 */
void Notice(sdk::Context& ctx, std::string_view message);

/**
 * @brief Remove a directory tree, read-only files included: git makes its objects read-only, and Windows will not
 * delete those as they are.
 */
void RemoveTree(const std::filesystem::path& path) noexcept;

} // namespace pash::plugins::git
