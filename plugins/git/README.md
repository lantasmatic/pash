# `git` — Sync a profile

Share a profile using an installed Git client and a remote you control. Git stores the encrypted vault. History can reveal device names, profile names and commit messages. Git may request its own credentials. Only `git merge` needs to unlock vault contents. pash accepts the subcommands below and does not pass arbitrary Git commands through.

- `git init [URL]` makes the profile directory a git repository of its own and commits the vault. With a URL, that is the remote to share it on.
- `git clone URL [PROFILE]` makes a new profile of a vault shared on a remote, as on a second device; by default the profile is named after the URL's last part, without `.git`. The clone is put together in a hidden directory and becomes a profile only once its vault is checked, so a failed clone leaves nothing behind. It needs no profile, and asks for no password: the vault opens with the master password it was shared with.
- `git remote [URL]` shows the remote, credentials masked, or sets it; `git remote --remove` removes it. A local path is made absolute.
- `git status` shows the branch, the remote, whether the vault changed since the last commit, and how far this device and the remote are apart, as of the last fetch. It never goes to the network.
- `git log [-n N]` shows the vault's history: commit, time (UTC) and message.
- `git commit [-m TEXT]` commits the vault's changes, for a repository without a remote: a history of the vault on this device alone.
- `git sync [-m TEXT]` commits the vault's changes, fetches the remote's, then pulls them (fast-forward only) or pushes this device's. When the vault changed on both sides, it stops and says so: `git merge` brings the two together, or `--keep-local` keeps this device's vault and pushes it, and `--take-remote` takes the remote's. Both make a merge commit, so the other side stays in the history; both ask first, or need `--yes`.
- `git merge` merges the remote's vault into this one, as of the last fetch, entry by entry against the last version both had. What changed on one side only is taken; an entry changed on both sides keeps both versions, the remote's beside it as `name (remote)`; something removed on one side and changed on the other comes back. A group goes only once nothing of this side is left in it. It opens the vault, so it asks for the master password, and for the one the remote's copy was saved with if that differs. It never undoes a master password changed on the remote: set the same one here with `profile passwd` first. The merge commit is made once the merged vault is saved; `git sync` shares it.

What git keeps: `pash.db`, `archive/`, `.gitignore` and `.gitattributes`, nothing else from the directory. `.gitignore` lists only those, and `.gitattributes` with `.git/info/attributes` keeps git from converting or filtering any of them, whatever a remote's own `.gitattributes` says. A vault coming from the remote is checked before it replaces this device's, and the one it replaces is kept as `pash.db.bak`.

How git runs: with hooks off, no fsmonitor, no symlinks, no line-ending conversion, no submodules, no `ext::` transport, and the repository named exactly, so a repository around the profile directory is never used. Standard input is empty: git asks for credentials on the terminal itself, and without one it is told not to ask. Commits are always made by the profile on this device, such as `alice <pash@laptop>`, whatever git's own configuration says, so the history tells which device changed the vault; the device name is the host name up to its first dot. The default messages ("Add the vault", "Update the vault") never name an entry: the remote should not learn the vault's layout. A message given with `-m` is shared too.

While `init`, `commit`, `sync` or a change of the remote runs, other pash processes wait for the vault, network time included; `status`, `log` and `remote` only share it. In the interactive shell, the next command reloads a vault that `git sync` pulled.

Setting (.pash.conf, change it with `config`): `git.program` is the git program, a name looked up in PATH or an absolute path. It is `git` by default.

## Try it inside pash

```text
git status
```

Shows the current profile's local state after setup. This command does not fetch remote changes.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/git/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestGit.cpp) · [All plugins](../README.md)
