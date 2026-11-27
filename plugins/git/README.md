# extensions - git

Share a profile's vault between devices through a git remote. The vault is the encrypted `pash.db`, so git and the remote only ever see ciphertext, and none of these commands asks for the master password. Only the subcommands below exist; git's own are not passed through.

- `git init [URL]` makes the profile directory a git repository of its own and commits the vault. With a URL, that is the remote to share it on.
- `git clone URL [PROFILE]` makes a new profile of a vault shared on a remote, as on a second device; by default the profile is named after the URL's last part, without `.git`. The clone is put together in a hidden directory and becomes a profile only once its vault is checked, so a failed clone leaves nothing behind. It needs no profile, and asks for no password: the vault opens with the master password it was shared with.
- `git remote [URL]` shows the remote, credentials masked, or sets it; `git remote --remove` removes it. A local path is made absolute.
- `git status` shows the branch, the remote, whether the vault changed since the last commit, and how far this device and the remote are apart, as of the last fetch. It never goes to the network.
- `git log [-n N]` shows the vault's history: commit, time (UTC) and message.
- `git commit [-m TEXT]` commits the vault's changes, for a repository without a remote: a history of the vault on this device alone.
- `git sync [-m TEXT]` commits the vault's changes, fetches the remote's, then pulls them (fast-forward only) or pushes this device's. When the vault changed on both sides, it stops and says so: `--keep-local` keeps this device's vault and pushes it, `--take-remote` takes the remote's. Both make a merge commit, so the other side stays in the history; both ask first, or need `--yes`.

What git keeps: `pash.db`, `archive/`, `.gitignore` and `.gitattributes`, nothing else from the directory. `.gitignore` lists only those, and `.gitattributes` with `.git/info/attributes` keeps git from converting or filtering any of them, whatever a remote's own `.gitattributes` says. A vault coming from the remote is checked before it replaces this device's, and the one it replaces is kept as `pash.db.bak`.

How git runs: with hooks off, no fsmonitor, no symlinks, no line-ending conversion, no submodules, no `ext::` transport, and the repository named exactly, so a repository around the profile directory is never used. Standard input is empty: git asks for credentials on the terminal itself, and without one it is told not to ask. Commits are always made by the profile on this device, such as `alice <pash@laptop>`, whatever git's own configuration says, so the history tells which device changed the vault; the device name is the host name up to its first dot. The default messages ("Add the vault", "Update the vault") never name an entry: the remote should not learn the vault's layout. A message given with `-m` is shared too.

While `init`, `commit`, `sync` or a change of the remote runs, other pash processes wait for the vault, network time included; `status`, `log` and `remote` only share it. In the interactive shell, the next command reloads a vault that `git sync` pulled.

Setting (pash.conf, change it with `config`): `git.program` is the git program, a name looked up in PATH or an absolute path. It is `git` by default.
