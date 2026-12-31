# PassBash user guide

Use pash to keep logins in an encrypted file called a **vault**. Start with a practice login. You can do the whole first session without signing up for anything.

1. [📥 Install and start pash](#install-and-start-pash)
2. [🔑 Save your first login](#save-your-first-login)
3. [📂 Use and organize logins](#use-and-organize-logins)
4. [🔐 Protect your passwords](#protect-your-passwords)
5. [💾 Find and back up your vault](#find-and-back-up-your-vault)
6. [🔄 Sync two devices](#sync-two-devices)
7. [📦 Update, move or uninstall](#update-move-or-uninstall)
8. [💻 Run from a terminal or script](#run-from-a-terminal-or-script)
9. [📚 Command reference](#command-reference)
10. [🧰 Troubleshooting](#troubleshooting)

## Install and start pash

A **terminal** is a window where you type instructions and press Enter to run them. Choose the instructions for your computer. You can use your regular account.

### Open a terminal

| Computer | Where to start | Go to your personal folder |
|---|---|---|
| Windows | Open Start, type **PowerShell** and open Windows PowerShell 5.1 or PowerShell 7. | `cd $HOME` |
| macOS | Press Command + Space, type **Terminal** and press Return. | `cd ~` |
| Linux | Open **Terminal** from the applications menu. | `cd ~` |

Run the last column's command, then type `pwd` and press Enter to see where you are. This is where the installer will offer to create a folder named `pash`.

### Install the latest stable release

These commands run a downloaded script. You can inspect the [PowerShell script](https://github.com/lantasmatic/pash/blob/main/scripts/install.ps1) or [shell script](https://github.com/lantasmatic/pash/blob/main/scripts/install.sh) first, or use the manual download below.

**Windows PowerShell**

```powershell
irm https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.ps1 | iex
```

**macOS or Linux** uses `curl`, `tar`, `awk`, `mktemp` and either `sha256sum` or `shasum`.

```sh
curl -fsSL https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.sh | sh
```

1. Check the **Destination** line. At `Use the default installation directory? [Y/n]`, press Enter or type `y` to keep it. To change it, type `n`, press Enter, then type the exact folder you want, including its final name. Choose a new or empty folder you can write to. To reinstall, select an existing portable installation and confirm replacement when prompted. Enter cancels replacement. Avoid shortcuts or symbolic links.
2. Wait for `Verified checksum` and `Installed Pash`. The installer checks the downloaded archive against the SHA-256 value published with the release.
3. In the same window, run `.\pash\pash.exe` on Windows or `./pash/pash` on macOS or Linux. If you picked a different folder, copy the launch command printed by the installer. Keep the executable, libraries and plugins together.

💡 Already installed? [Update your copy](#update-move-or-uninstall).

### Manual download

Open the [latest release](https://github.com/lantasmatic/pash/releases/latest) and expand **Assets**. Pick the archive for your system, skipping the source code downloads. Look for `windows-x64.zip`, `macos-arm64.tar.gz` (Apple silicon) or `linux-x64.tar.gz`. The published assets determine which combinations are available. Check your processor in Windows **Settings → System → About**, in **About This Mac**, or with `uname -m` on Linux (`x86_64` means x64).

Extract the whole archive. In PowerShell, type `cd ` (including the space), then drag the extracted folder into the window and press Enter. You can also type its full path in quotes after `cd`. Run `.\pash.exe`. On macOS or Linux, open a terminal in the extracted folder and run `./pash`.

### Optional shortcut

PATH is the list of folders your terminal searches for programs. The installer leaves it alone. You can always use the full launch command.

To start pash by typing just `pash`, follow the instructions the installer prints for your system. Add the folder **containing** the executable.

- **Windows** — search Start for **Edit environment variables for your account**. Under **User variables**, edit **Path**, select **New**, paste the folder path and confirm. Open a new terminal and run `Get-Command pash`.
- **macOS and Linux** — add the exact line printed by the installer to the file it names. Typical files are `~/.zshrc` for Zsh, `~/.bashrc` for Bash and `~/.config/fish/config.fish` for Fish. Open a new terminal and run `command -v pash`.

If another copy appears, use the full launch command for the one you want. Whenever this guide uses `pash` in the system terminal, you can substitute that full launch command.

## Shell completion

Add the pash installation directory to `PATH` before the completion block.
Run `pash completion setup` from Bash, Zsh or PowerShell 7 and confirm the
detected startup file. Setup writes a script beside the executable and adds
a short loader to your profile. Open a new shell and press Tab to complete
commands, subcommands and options. Rerun setup after changing plugins.
Use `pash completion unset` to remove the loader.

Setup needs write access to the installation directory. The loader finds
`pash` on `PATH` at startup and loads `pash.completion.bash`, `pash.completion.zsh`
or `pash.completion.ps1` from the same directory. Unset keeps the script
available for other profiles. Rerun setup to replace an older inline block.

If pash cannot identify your shell or Bash startup file, it asks you to
choose. Zsh uses `$ZDOTDIR/.zshrc` when ZDOTDIR is exported and `~/.zshrc`
otherwise. Both setup and unset ask before editing the file. Press Enter
to cancel. For scripts, use the global `--yes` flag and specify the shell
and file explicitly to avoid prompts.

```bash
pash --yes completion setup bash --profile ~/.bashrc
pash --yes completion unset bash --profile ~/.bashrc
```

PowerShell uses the current user's all-hosts profile by default.
To target the current host instead, use `pash completion setup pwsh --profile $PROFILE`
and the same arguments with `unset`. Keep the generated comment markers
intact so pash can update or remove the block. If pash reports damaged
markers, inspect the file and repair the block before retrying.

Completion uses a snapshot of the registered commands. It never opens
the vault or suggests entry names or secrets.

## Save your first login

A **profile** is a name for one vault on this computer. Alice will save a practice GitHub login. Nothing here connects to GitHub or changes an account.

1. When pash asks `There is no profile yet. Create one now? [Y/n]`, press Enter. If you already have profiles, pash may select one or ask you to choose. Use a separate practice profile with `profile create practice` followed by `profile use practice` to avoid editing an existing vault.
2. On first launch, enter `alice` as the profile name. Names can contain 1–32 letters (A–Z or a–z), digits, hyphens or underscores. Pick a long, unique **master password** and enter it twice. pash requires at least eight characters. The stars hide what you type. Keep the password somewhere safe. **There is no reset for a forgotten master password.**
3. Wait for `alice:/$`. That's the pash prompt. Type only the commands below, one at a time. Leave off the word `pash` while you're inside the program.

### Make a group and add a username

```text
mkdir /work
edit /work/github username alice
```

Enter the master password again when asked. The first command that needs your vault unlocks it. A **group** is like a folder inside pash. The second line creates an **entry** named `github` with a **field** named `username`. Returning to the prompt without a message is normal.

### Add a password

```text
edit /work/github password
```

At `New value`, type a made-up password for this login. At `Again`, enter it a second time. Keep the password off the command line, where history could record it. pash recognizes `password` as a sensitive field.

### Check and copy it

```text
cat /work/github
```

✅ You should see something like this.

```text
/work/github
  0  username  alice
  1  password  ******
```

The stars mean the value is hidden. Copy it with this command.

```text
clip --entry /work/github
```

This copies the first sensitive field. For a real login, paste it into the intended password box with Ctrl + V or Command + V. Read the message about clipboard clearing. To clear the current clipboard immediately, use `clip --clear`. Type `exit` to quit. Changes are saved automatically.

Next time, launch pash the same way and try `cat /work/github`. You only need to create the profile and entry once.

## Use and organize logins

The examples below run **inside pash**. Type `help` to explore or `help edit` to see one command's options.

| I want to… | Try this | What happens |
|---|---|---|
| Find a login | `find github` | Lists matching names, ignoring case. |
| See my folders | `tree /` | Shows groups and entries from the top. |
| Work in a group | `cd /work` then `ls` | Later commands can use `github` for `/work/github`. |
| See my location | `pwd` | Shows the current group. Use `cd /` to go back to the top. |
| Copy one field | `clip --entry /work/github --field username` | Copies Alice's username. |
| Add a note | `edit /work/github --note` | Opens a text editor. Finish with Ctrl + D. Notes are visible and searchable. |
| Rename an entry | `mv /work/github /work/github-old` | Changes the path. Reverse the two paths to rename it back. |
| Remove an entry | `rm /work/github-old` | Asks before deleting. Check the name carefully. |

Paths beginning with `/` start at the top of the vault. They refer to items inside pash. Quote names with spaces, as in `mkdir "/side projects"`.

With color enabled, pash shows HTTP and HTTPS links in bright blue with an underline. In the `edit` preview, the selected value appears in bold cyan, including links and masked passwords. Try `edit /work/github website https://github.com` followed by `cat /work/github`. pash checks the value regardless of the field name. Copying a result with `clip` or redirecting a single field or note gives you the original text.

### Edit several fields together

Run `edit /work/github`. Use the arrow keys to select a field, Enter to edit, `a` to add and `d` to delete. Use `s` to change whether a field is sensitive. Press `q` and confirm to save, or Ctrl + C to discard changes after confirmation. An idle timeout discards the draft. Close the form before using the same vault in another window.

### Generate a password for a new account

For a new example account called `forum`, run these lines separately.

```text
generate --set /work/forum password
clip --entry /work/forum
```

The first command creates and stores a random password without displaying it. Paste it into the site's password box to finish signing up. ⚠️ **Generating into an existing field replaces its value.** When changing a login, keep the old password until the site accepts the new one. You can use a separate field such as `new-password` and copy it with `--field new-password`.

### Save some typing

- Press Tab to complete commands and paths. Press Up to recall a previous line.
- After `find github`, if the result you want is labeled `$0`, type `cat $0`. The first ten results can use `$0` through `$9`. Later commands can reuse these slots. `flush` forgets them.
- `generate` alone **shows** a new password. In the interactive shell, `clip $0` copies its first result. Prefer `generate --set` for a stored login.

## Protect your passwords

- Type `lock` before stepping away. Use `unlock` or run a vault command to unlock again. The default idle timeout is 10 minutes.
- Use `edit /work/github recovery-code -s` to create a new sensitive field. For an existing field, `-s` only marks it sensitive. Run `edit` again without `-s` to change its value. Avoid secrets in notes and names.
- `cat --show /work/github` reveals sensitive values on screen. Consider who can see your terminal, including screen shares and recordings.
- pash normally tries to clear a copied password after 30 seconds if the clipboard still contains it. Some backends cannot do this. Clipboard history and other apps may retain copies.
- Run `passwd` to change the current profile's master password. You need the old password. Earlier backups may still require it.
- Plugins run inside pash. Install only plugins you trust.

### Settings and profiles

Try `config --keys` to see settings and defaults, or `config --path` to locate the settings file. These examples change your preferences.

```text
config auto-lock 5
config clipboard-clear 15
config color never
```

The first two values are minutes and seconds respectively. Zero disables that timer. Use `config --unset color` to restore automatic colors.

Use `profile list` to see your profiles, `profile use alice` to switch and `profile info` to check the active profile's directory. With several profiles, `config default-profile alice` selects Alice at the next startup.

## Find and back up your vault

The portable download contains the program. Your data normally lives in a separate folder. **Run `profile info` and record the directory before moving or uninstalling anything.**

| System | Usual data folder |
|---|---|
| Windows | `%APPDATA%\pash` |
| macOS | `~/Library/Application Support/pash` |
| Linux | `~/.local/share/pash` or `$XDG_DATA_HOME/pash` if set |

Inside that folder, Alice's encrypted file is `vault/alice/pash.db`. Run `config --home` inside pash or `pash config --home` in your terminal to print the active folder. To set a [default folder](../README.md#configuration), add `default-home = ~/Documents/pash` to the file shown by `config --path`. This setting applies on the next launch and leaves existing vaults in place.

pash checks `--home`, `PASH_HOME`, then `default-home` before using the usual location. If you previously kept a `vault` folder beside pash, pass its parent directory with `--home` to keep using it.

For a separate test session, run `pash --config ./test.conf --home ./test-data`. The `config` command reads and edits only the selected file. You can set `PASH_CONFIG` to reuse that file across launches. An explicit `--config` takes precedence.

### Make a backup and check it

1. Close pash on this computer. Copy the profile's `pash.db` to a separate, protected location. Keep dated copies. The adjacent `pash.db.bak` can hold the previous version, but a later save can replace it.
2. To check or restore a backup, make a new folder named `restore-check`. Inside it create `vault`, then inside that create `restored`. Put a **copy** of the backup there with the name `pash.db`.
3. Open a terminal in the folder containing `restore-check`. Run `pash --home ./restore-check` using your full launch command if needed. Type `tree /` and unlock with the password used when the backup was made.
4. After checking the contents, exit. To keep this as a separate profile, copy the `restored` folder into your usual `vault` folder under an unused profile name. Reopen pash and choose that profile. Keep the original intact.

## Sync two devices

This optional feature requires Git on both devices and an empty private Git repository you control. Get its address from your Git host. Use your usual Git credentials. Keep credentials out of the address and commit messages. The remote stores encrypted vault data. Git history can also reveal profile and device names, times and messages. Keep independent backups.

1. On the first device, open Alice's profile in pash. Run `git init URL`, replacing `URL` with the repository address. Run `git sync` to upload.
2. On the second device, run `pash git clone URL alice` in the **system terminal** with an unused profile name. Open pash, choose Alice and use the same master password to unlock.
3. Run `git sync` inside pash before and after making changes on each device. `git status` shows the last known state. `git log` shows the history.
4. If both devices changed the vault, `git sync` stops. Run `git merge`, supply the requested master passwords, review the entries with `tree /` and run `git sync` again. An entry edited on both devices can appear twice, with ` (remote)` appended to the remote copy. Check both versions before removing either one. Then sync the other device.

## Update, move or uninstall

**Update.** Close other sessions. From your system terminal run `pash update --check` to check or `pash update` to review the release notes and decide. Substitute your launch command for `pash` if needed. Enter declines the update. Inside the interactive shell, `update` only checks. Use `pash update --force` to allow the latest stable release even if it is the same version or older. This still asks for confirmation. For an unattended upgrade, `pash --yes update` skips confirmation.

**Repair.** To restore missing or modified package files at the current stable version, run `pash update --force`. Save any local edits to bundled files elsewhere before confirming. If pash cannot start or an older updater refuses the repair, rerun the installer in the same folder. Both methods preserve files outside the package inventory, including your vault, configuration and custom plugins. A symbolic link in place of a package file or a new package path occupied by an unrelated file stops the repair. Move the conflicting entry aside before retrying.

Automatic installation needs a writable official portable release, its original `pash-files.txt`, `curl` and `tar` (Windows needs ZIP support). The updater checks a signed manifest and file hashes. Windows completes installation after exit. Start pash again to see the result. For a locally packaged test build, see [testing GitHub updates](DEVELOPMENT.md#test-a-github-update-from-a-local-package). For other installations, use your original installation method. For an interrupted update, follow the recovery steps under **Updating pash** in the bundled README.

**Move.** Back up the vault, close pash and move the entire installation folder. Adjust PATH if needed. Check `profile info` after launching the moved copy. For another computer, also transfer your data or use the sync steps above.

**Uninstall a portable copy.** Back up and verify your vault first. Close pash, remove its PATH entry if you added one, and remove the program folder only after checking it contains no data you want to keep. Leave your data folder in place if you plan to use it again.

## Run from a terminal or script

The rest of this section runs **outside pash**. Replace `pash` with the installer's launch command if it isn't on PATH.

```sh
pash --version
pash help
pash -u alice ls -1 /work
pash -u alice clip --entry /work/github
```

Each invocation runs one command and exits. Global options like `-u` go before the command. A vault command may ask for the master password each time. Data goes to standard output, diagnostics to standard error.

For automation, `--password-stdin` reads the master password from the first line of standard input. With `edit ENTRY FIELD --stdin` the next line supplies the field value. Feed these from a protected source. Avoid recording secrets in command arguments, shell history, scripts or logs. Check the process exit status before continuing. Some commands require a terminal.

### Install without a prompt

Provide the exact destination folder. For a new or empty folder use the commands below. To replace an existing portable installation without prompting, insert `--force` after `sh -s --` on Linux or macOS, or append `-Force` on Windows. Close all pash sessions first.

**Linux or macOS**

```sh
curl -fsSL https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.sh | sh -s -- "$HOME/apps/pash"
```

**Windows PowerShell**

```powershell
& ([scriptblock]::Create((irm https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.ps1))) -InstallDir "$HOME\apps\pash"
```

## Command reference

Inside pash, use `help NAME` for options. In your regular terminal, type `pash help NAME`. Parentheses or dim text in the command list indicate unavailable commands. A star or yellow text indicates a password prompt. For commands with subcommands, choose one word, for example `profile list`.

| Task | Commands |
|---|---|
| Get help or check the installation | `help`, `version`, `plugins`, `update` |
| Navigate and search | `pwd`, `cd`, `ls`, `tree`, `find` |
| Create, rename or remove | `mkdir`, `touch`, `mv`, `rm` |
| Read and change entries | `cat`, `edit` |
| Generate or copy | `generate`, `clip` |
| Manage profiles | `profile` with `list`, `create`, `info`, `use`, `rename`, `passwd` or `delete`. Use `passwd` alone to change your master password. |
| Manage the session | `lock`, `unlock`, `history`, `clear`, `flush`, `exit` |
| Set preferences and variables | `config`, `set`, `unset`, `echo` |
| Sync a vault | `git` with `init`, `clone`, `remote`, `status`, `log`, `commit`, `sync` or `merge` |

## Troubleshooting

| What happened | What to try |
|---|---|
| Command not found | Use the full command printed by the installer. Check your current folder with `pwd`. |
| Installation folder isn't empty | For an existing portable installation, run `pash update` or confirm a reinstall. If `pash-files.txt` is missing or invalid, choose a new folder. |
| No unique release | Check the available release assets. If your platform is missing, see the [build instructions](DEVELOPMENT.md). |
| Checksum mismatch | Stop. Check the official release and retry with a fresh download. Never skip the check. |
| My typing looks hidden | Password prompts conceal the characters. Type carefully and press Enter. |
| No profile found | Check the data folder with `config --home` and run `profile list`. Check `--home` and `PASH_HOME` before creating another profile. |
| Command missing | Run `plugins`. Keep the original libraries and plugins with the executable. |
| Clipboard unavailable | On Linux check for `wl-clipboard` on Wayland or `xclip` or `xsel` on X11. Check that `PASH_CLIPBOARD` isn't set to `none`. |
| Vault busy | Finish any open edit form or sync in another window, then retry. |
| Update interrupted | Close pash and the updater, then follow the recovery instructions in the bundled README. |

💬 Found a bug or have an idea? Run `pash issue` in your terminal or `issue` inside pash for a short guide and links to the GitHub bug report and feature request forms. The command only prints instructions. Search [existing issues](https://github.com/lantasmatic/pash/issues) first. Use made-up data and remove private information before posting.
