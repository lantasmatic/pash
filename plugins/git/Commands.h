/**
 * @file Commands.h
 * @brief The subcommands of `git` (ARCHITECTURE.md §12.2). Each needs Profile access; plugin.cpp says which lock.
 */

#pragma once

#include <pash/sdk/sdk.h>

namespace pash::plugins::git
{

/// `git init [URL]`: make the profile a repository of its own, and commit the vault.
sdk::ExitCode Init(sdk::Context& ctx, const sdk::Arguments& args);

/// `git clone URL [PROFILE]`: a new profile from a vault shared on a remote. Needs no profile.
sdk::ExitCode Clone(sdk::Context& ctx, const sdk::Arguments& args);

/// `git remote [URL | --remove]`: show, set or remove `origin`.
sdk::ExitCode Remote(sdk::Context& ctx, const sdk::Arguments& args);

/// `git status`: what changed, and what is left to sync as of the last fetch. Offline.
sdk::ExitCode Status(sdk::Context& ctx, const sdk::Arguments& args);

/// `git log [-n N]`: the vault's history.
sdk::ExitCode Log(sdk::Context& ctx, const sdk::Arguments& args);

/// `git commit [-m TEXT]`: commit the vault's changes, without a remote.
sdk::ExitCode Commit(sdk::Context& ctx, const sdk::Arguments& args);

/// `git sync [-m TEXT] [--keep-local | --take-remote]`: commit, fetch, then fast-forward or push.
sdk::ExitCode Sync(sdk::Context& ctx, const sdk::Arguments& args);

/// `git merge`: the remote's vault merged into this one, entry by entry; committed once the host saved it.
sdk::ExitCode Merge(sdk::Context& ctx, const sdk::Arguments& args);

} // namespace pash::plugins::git
