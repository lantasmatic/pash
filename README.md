# PassBash (pash)

> 🔑 **Your password manager in command-line across all platforms.** 🪟🍎🐧

PassBash is a command-line password manager for Windows, macOS and Linux. Your sticky notes can retire.

[![GitHub Release](https://img.shields.io/github/v/release/lantasmatic/pash?label=Release&color=yellow)](https://github.com/lantasmatic/pash/releases/latest)
[![C++ 20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=%2300599C)](https://en.cppreference.com/w/cpp/20)
[![Stars](https://img.shields.io/github/stars/lantasmatic/pash?style=social)](https://github.com/lantasmatic/pash/)

[![Release Build](https://github.com/lantasmatic/pash/actions/workflows/release.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/release.yml)
[![Docs Build](https://github.com/lantasmatic/pash/actions/workflows/docs.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/docs.yml)
[![CI](https://github.com/lantasmatic/pash/actions/workflows/pr.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/pr.yml)

[📖 User guide](docs/USER_GUIDE.md) · [🛠️ Developer guide](docs/DEVELOPMENT.md) · [📚 API reference](https://lantasmatic.github.io/pash/topics.html)

## Why pash?

- 🔐 **Keep it local.** Your vault uses Argon2id and XChaCha20-Poly1305. No account required.
- 🔍 **Find a login quickly.** Organize entries in folders, search by name and press Tab to complete commands.
- 🎒 **Take it with you.** The whole application runs from one folder.
- 🔄 **Sync when you want.** Use your own Git remote to share an encrypted vault across devices.

## Install

Open a terminal in a folder where you want to keep pash. These commands download and run the installer, and by default installs to `./pash` in your current working directory. You can also [download a portable archive](https://github.com/lantasmatic/pash/releases/latest) yourself.

**Linux or macOS** — open Terminal and paste this line.

```sh
curl -fsSL https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.sh | sh
```

**Windows** — open Windows PowerShell 5.1 or PowerShell 7 and paste this line.

```powershell
irm https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.ps1 | iex
```

Press **Enter** or type **y** to use the default `./pash` folder. Type **n** to choose another folder. If the folder contains a portable installation, the installer asks before replacing its files. The installer checks the archive's SHA-256 checksum and leaves your PATH unchanged. It is recommended to add pash to `PATH` for easier access.

## Shell completion

Add the pash installation directory to `PATH` before the completion block.
Run `pash completion setup` from Bash, Zsh or PowerShell 7 and confirm the
detected startup file. Setup writes a script beside the executable and adds
a short loader to your profile. Open a new shell and press Tab to complete
commands, subcommands and options. Rerun setup after changing plugins.
Use `pash completion unset` to remove the loader.

## Your first login

1. In the same terminal, run `pash` on Linux or macOS, or `pash.exe` on Windows. For a custom folder, use the launch command the installer prints.
2. Accept the offer to create a profile. Name it (e.g. `alice`) and enter a unique master password twice. Keep it somewhere safe. There's no password reset.
3. At the `alice:/$` prompt, try these lines **one at a time**. Use a made-up login password. The first command asks for your master password again. Type passwords only at the hidden prompts.

```text
mkdir /work
edit /work/github username alice
edit /work/github password
cat /work/github
clip --entry /work/github
exit
```

You should see Alice's username and a masked password. The `clip` command copies the password to your clipboard. Use `clip --clear` before exiting if you want to clear it immediately. Changes are saved automatically.

Learn to generate passwords, back up your vault and troubleshoot setup in [User Guide](docs/USER_GUIDE.md).

## Configuration

Run `pash config --home` (or `config --home` inside pash) to print the active
data directory. `pash config default-home` shows the saved setting, which can
differ from the active path.

Run `pash config --path` to see which file pash reads and edits. It uses
`--config FILE`, then a nonempty `PASH_CONFIG`, then `~/.pash.conf`
(`%USERPROFILE%\.pash.conf` on Windows). Only the selected file is read.
A missing file gives you the built-in defaults until you save a setting.

To try pash with local settings and data, run these commands from the same directory.

```sh
pash --config ./test.conf --home ./test-data config auto-lock 5
pash --config ./test.conf --home ./test-data
```

To change the default data directory for the active configuration, run

```sh
pash config default-home ~/Documents/pash
pash config default-home
pash config --unset default-home
```

You can also put `default-home = ~/Documents/pash` in the file. Relative paths
start in the configuration file's directory. A leading `~/` refers to your user home.
The change takes effect on the next launch. pash checks `--home`, `PASH_HOME`,
and `default-home` in that order before using the OS default.

**Upgrading a portable installation**  A `vault/` folder beside the executable
no longer selects the data directory automatically. To keep using those profiles,
set `PASH_HOME` or pass `--home` with the directory containing `vault/`.
Your files stay in place.

If the configured directory is missing, pash asks before creating it. Declining
exits with an error. Use `--yes` to approve creation without a terminal.
You can still run `pash config` to fix the path. Changing the setting leaves
existing vaults and plugins in place.

> **Upgrading from per-home settings**
> 
> pash no longer reads `<data-home>/pash.conf` automatically. Copy the settings you want to keep into `~/.pash.conf`. If you used multiple homes, merge their files by key and review `password-command`, `default-profile`, and plugin settings carefully. They now apply to every home. The old files remain untouched.

## Updating pash

Close other sessions. In your regular terminal, run `./pash/pash update` from the installation folder. Use `pash update` if you added pash to PATH. Review the release notes and confirm to install. Inside pash, `update` only checks for releases.

**Repair a portable copy.** Run `pash update --force` to reinstall the latest stable release, even if it is the same version or older. Confirming replaces missing or modified package files. Vaults, configuration and extra plugins stay in place. If pash cannot start or an older updater refuses the repair, rerun the installer, select the existing folder and confirm replacement. If `pash-files.txt` is missing or invalid, install into a new folder.

**Interrupted update?** Wait until pash and the updater have exited. In the installation folder, if `.pash-update/journal` exists, run `./.pash-update/pash-updater --recover` or `.\.pash-update\pash-updater.exe --recover` in PowerShell to restore the previous release. If there's no journal and no update running, move the leftover `.pash-update` folder aside before retrying.

## Build from source

The [developer guide](docs/DEVELOPMENT.md) covers portable builds on all three platforms and system-wide installation on Linux and macOS.

## Contributing

👋 Found a confusing instruction? Have a plugin idea? [Report an issue](https://github.com/lantasmatic/pash/issues) or [make your first contribution](CONTRIBUTING.md). A clearer sentence counts too.
