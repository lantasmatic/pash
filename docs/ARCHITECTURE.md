# PassBash Architecture

🧭 For a guided start, see the [developer guide](DEVELOPMENT.md). The numbered sections below describe the design. Planned commands are listed separately in section 12.2.

## Contents

1. [Goals and non-goals](#1-goals-and-non-goals)
2. [Overview](#2-overview)
3. [Components](#3-components)
4. [CLI experience](#4-cli-experience)
5. [Permission and session model](#5-permission-and-session-model)
6. [Core: data model and storage](#6-core-data-model-and-storage)
7. [Algo: cryptography](#7-algo-cryptography)
8. [Console: terminal I/O](#8-console-terminal-io)
9. [Plugin system](#9-plugin-system)
10. [Shell internals](#10-shell-internals)
11. [Filesystem layout](#11-filesystem-layout)
12. [Commands and feature parity](#12-commands-and-feature-parity)
13. [Build system](#13-build-system)
14. [Risks and upstream issues](#14-risks-and-upstream-issues)
15. [Roadmap](#15-roadmap)
16. [Appendix A: PassBashPro plaintext dump](#appendix-a-passbashpro-plaintext-dump)

---

## 1. Goals and non-goals

### Goals

| Goal | What it means concretely |
|---|---|
| **Friendly CLI** | Bash-like grammar with `-s`, `--long`, `--` and bundled flags. Generated `--help`, "did you mean" hints, tab completion, colors only on a TTY, stable exit codes, and output safe to pipe. |
| **Permission control** | Every command declares the access it needs. The host decides when to prompt for the master password and what parts of the vault the command can reach. |
| **Non-login commands** | Commands that don't need the vault (`help`, `version`, `gen`, `profile list`) never ask for a password. Vault commands work one-shot from any shell (`pash cat /work/github`) and unlock just in time. The interactive REPL is optional. |
| **Plugins** | Everything except shell built-ins is a shared library loaded at runtime through [cloader](https://github.com/Lord-Turmoil/cloader). |
| **Cross-platform** | Linux, macOS and Windows from one CMake build. No platform APIs outside dedicated platform files, which every platform compiles and which guard their contents with the `PASH_PLATFORM_*` macros (§13). |
| **Safe storage** | Argon2id + XChaCha20-Poly1305, a versioned file format, atomic saves, concurrent-access protection, and a legacy plaintext reader. |

### Non-goals

- **Sandboxing plugins.** Plugins are in-process C++ code and therefore fully trusted. Access levels catch mistakes and drive prompting; trust is enforced when plugins are discovered (§9.7).
- **A stable C ABI for third-party binary plugins.** Plugins are built with the same toolchain as the host (§9.1).
- **Cloud sync.** Sync is delegated to git (the `git` plugin).

---

## 2. Overview

```mermaid
flowchart TB
    subgraph exe["pash (executable)"]
        shell["shell<br/>Dispatcher · Session · REPL · PluginManager · built-ins"]
    end
    subgraph so["shared libraries"]
        sdk["pash-sdk<br/>plugin API + shared helpers"]
        core["pash-core<br/>vault model · storage"]
        console["pash-console<br/>terminal I/O"]
    end
    subgraph plugins["plugins/ (MODULE libraries, one command each)"]
        p1["ls"]
        p2["cat"]
        p3["git"]
        p4["…"]
    end
    algo["pash::algo (static)<br/>crypto primitives"]

    shell --> sdk
    shell --> cloader["cloader (static)"]
    shell --> cli11["CLI11 (header-only)"]
    sdk --> core
    sdk --> console
    core --> algo
    core --> tinyxml2["tinyxml2 (static)"]
    algo --> monocypher["Monocypher (static)"]
    p1 --> sdk
    p2 --> sdk
    p3 --> sdk
    shell -.->|dlopen through cloader| plugins
```

**Layering rules** (enforced by target link dependencies):

- `algo` knows nothing about vaults, files or terminals.
- `core` works only on the data model and its files. It knows nothing about users, profiles, the shell or terminals, as stated in `pash/core/README.md`.
- `console` is generic terminal I/O and depends on no other pash component. Hidden input goes into a buffer the caller supplies (§8.6), so console needs no secure memory of its own.
- Plugins include only `<pash/sdk/sdk.h>` from Pash. It provides plugin interfaces and shared helpers and re-exports selected `core`, `console` and `algo` APIs in their original namespaces.
- **CLI11 is private to the shell.** Commands declare their arguments as plain data (`sdk::ArgSpec`) and receive the parsed values (`sdk::Arguments`), so neither the SDK nor any plugin compiles against CLI11 (§9.9).
- `shell` implements the SDK interfaces. It owns users and profiles, sessions, passwords, plugin loading and dispatch.
- Plugins depend only on `pash::sdk`.

---

## 3. Components

| Target | Kind | Source dir | Links | Responsibility |
|---|---|---|---|---|
| `pash::algo` | STATIC, PIC | `pash/algo` | monocypher (private) | Argon2id, XChaCha20-Poly1305, OS CSPRNG, secure wipe, `SecureBuffer`, `SecureString`, `Key` |
| `pash::core` | SHARED | `pash/core` | algo (public), tinyxml2 (private) | Vault model, `VaultPath`, transactions, plain XML codec, encrypted container, `VaultStore`, PassBashPro XML reader, atomic write, file lock, errors |
| `pash::console` | SHARED | `pash/console` | the thread library (private) | Controlling terminal and key decoding, colors and styled output, tables and trees, PS1 prompts, line editor and multi-line text area, prompts and hidden input, spinner and progress bar |
| `pash::sdk` | SHARED | `pash/sdk` | core, console, `cloader::headers` (all public) | Plugin API, argument specs and parsed arguments, shared UI helpers, service interfaces |
| `pash` | EXECUTABLE | `pash/shell` | sdk, cloader, CLI11 (private) | Bootstrap, global options, paths, config, profiles, session, unlock, registry, dispatcher, REPL, plugin manager, built-ins, platform hardening |
| `<cmd>` | MODULE | `plugins/<cmd>` | `pash::sdk` only | Exactly one command |

**Why core, console and sdk are shared libraries.** Plugins need rich access to the vault model and the terminal. If each plugin linked them statically, the process would hold duplicate copies of their state and of every vtable and typeinfo. Exceptions and polymorphic types would then stop working reliably across the boundary. Shared libraries give one copy per process.

**Why algo stays static.** It has no state, and its secure memory comes straight from the operating system rather than the C++ heap. A copy linked into more than one binary is therefore harmless. Core's API uses algo types (`SecureString` passwords, `KdfParams`, and the `Key` inside `UnlockedVault`), so algo is a public dependency of core. Every binary that uses those types links its own copy, which plugins get through the SDK; `generate` uses `algo::RandomBytes`. This only stays harmless while algo holds no state: **algo must never gain a memory pool, a cache or any other global.**

**Why cloader is linked only into the executable.** cloader keeps a static handle-to-path map in `NativeLoaderUnix.cpp`. A second copy of that map in a plugin would be a bug waiting to happen. Plugins only need the header-only `cloader::Loadable` and the factory macros, which they get through cloader's headers-only target `cloader::headers`.

### Source tree

```
pash/
├── CMakeLists.txt  CMakePresets.json  .clang-format
├── .github/workflows/pr.yml  ci.yml  sanitize.yml  release.yml  docs.yml
├── scripts/                   # portable installers, release inventory and signing
├── docs/                      # guides and Doxygen configuration
├── cmake/layout.cmake          # build/install directories, RPATHs, plugin suffix
├── cmake/common.cmake          # pash_configure_target / pash_add_library / pash_add_executable / pash_add_plugin
├── cmake/sanitizers.cmake      # PASH_SANITIZERS, applied to every target
├── vendors/                    # dependency submodules and their CMake targets
├── pash/
│   ├── algo/     include/pash/algo/*.h     src/
│   ├── core/     include/pash/core/*.h     src/
│   ├── console/  include/pash/console/*.h  src/  src/posix/  src/windows/  tools/
│   ├── sdk/      include/pash/sdk/*.h      src/
│   └── shell/    src/  src/builtins/  src/platform/
├── plugins/
│   └── <cmd>/    CMakeLists.txt  plugin.cpp  README.md   (edit and git add files of their own)
└── tests/        algo/  core/  console/  sdk/  shell/  commands/  integration/  plugins/  demo/
```

The header layout `include/pash/<component>/` mirrors cloader, so includes read `#include <pash/core/Vault.h>`.

---

## 4. CLI experience

### 4.1 Grammar and modes

```
pash [GLOBAL OPTIONS] [COMMAND [ARGS...]]
```

| Invocation | Mode | Behaviour |
|---|---|---|
| `pash cat /work/github` | **one-shot** | Runs one command. Unlocks only if the command needs it, saves if it changed anything, wipes the key, exits. |
| `pash` on a TTY | **REPL** | Picks a profile and shows the prompt `alice:/work/github$ `. The vault stays locked until the first command that needs it (§5.6). |
| `pash < script` | **batch** | Roadmap: commands read line by line from non-TTY stdin. |

The root parser uses CLI11's `prefix_command()`. Everything after the first positional argument is parsed by the shell against that command's argument spec (§9.9). So `pash -u alice rm -r /old` gives `-u alice` to pash and `-r /old` to `rm`.

### 4.2 Global options

| Option | Env | Meaning |
|---|---|---|
| `-u, --user <profile>` | `PASH_USER` | Profile to use (§5.3 explains how the default is resolved) |
| `--home <dir>` | `PASH_HOME` | Data home (§11.1) |
| `--config <file>` | `PASH_CONFIG` | Configuration file (§11.1) |
| `--password-stdin` | | Read the master password from the first line of stdin |
| `--password-fd <n>` | | Read the master password from file descriptor *n* |
| `--color <auto\|always\|never>` | `NO_COLOR` | Color policy. `auto` means only on a TTY with `TERM≠dumb`. |
| `-y, --yes` | | Answer "yes" to confirmations (needed for destructive commands without a TTY) |
| `-q, --quiet` | | Suppress informational stderr output |
| `-v, --verbose` | | More diagnostics. `-vv` also sets `CLOADER_LOG=debug` before plugins load. |
| `--plugin-dir <dir>` | `PASH_PLUGIN_PATH` | Extra plugin directory, for development. pash prints a notice when it is used. |
| `--no-plugins` | | Safe mode: built-ins only |
| `-h, --help` / `-V, --version` | | |
| | `PASH_CLIPBOARD` | The clipboard to use: `auto` (the default), `none`, or a backend: `windows`, `pbcopy`, `wl-copy`, `xclip`, `xsel`, `osc52` (§4.6). The test scripts set `none`. |

There is **no option that takes a password or secret value on the command line.** Argv is visible in `ps` and lands in shell history. PassBashPro's `-p`, `export <pw>` and `checkout -u U -p P` are deliberately gone.

### 4.3 Help

- `pash help` lists the names of the commands, without aliases or descriptions, so that the list fits in a window. They come under headings: Navigation, Entries, Secrets, Profiles and Shell (`sdk::category`), then any other category alphabetically. Under each heading the names are sorted and laid out in columns, down then across, as wide as the terminal (80 elsewhere, pipes included). Every heading uses the same column width, that of the widest name, so the names line up from one heading to the next. Plugins that failed to load are summarised at the bottom. Inside a nested shell it lists only what is offered there.
- Each name shows whether the command can run now:

  | State | Without color | With color |
  |---|---|---|
  | Runs as it is | `name` | plain |
  | Asks for the master password first: it reads or writes the vault and the vault is locked, or it always asks (`CommandFlag::Reauth`, as `passwd`) | `name*` | yellow |
  | Not available here: interactive shell only, needs a terminal, or needs a profile and none resolves | `(name)` | dim |

  With color the names are only colored; the symbols are for output without it. A legend line explains the states that appear. The state comes from the access and flags a command declares, so a command that needs more for some arguments (`git sync`, `clip --entry ENTRY`) shows what it always needs. `help <cmd>` lists everything as notes, such as `needs unlock, writes` or `asks to confirm`.
- `pash help <cmd>` and `pash <cmd> --help` show the same text. The shell renders it from the command's argument spec (with CLI11's formatter, inside the shell), so every command looks the same and rendering help runs no plugin code.
- Help stays short. It never shows which arguments exclude each other; the parser still refuses such a combination, naming both. A long list of choices can be left out with `HideChoices()` (§9.9), as `config` does: `config --keys` lists its keys instead.
- Help never triggers a password prompt.

### 4.4 Errors and exit codes

Diagnostics go to **stderr** as `pash: <cmd>: <message>`. A hint line follows when the host can offer one:

```
pash: lss: unknown command
hint: did you mean 'ls'?           # edit distance over names and aliases
pash: cat: no profile found
hint: create one with 'pash profile create <name>'
```

| Code | Name | When |
|---|---|---|
| 0 | `Ok` | |
| 1 | `Error` | The command failed (not found, already exists, …) |
| 2 | `Usage` | Bad arguments, unknown command |
| 3 | `AuthFailed` | Wrong master password (after 3 attempts on a TTY) |
| 4 | `NeedsInteraction` | A password or confirmation is needed but no TTY or password source is available |
| 5 | `Busy` | The vault is locked by another process, or it changed on disk mid-operation |
| 130 | `Interrupted` | Ctrl-C |

### 4.5 Output discipline

- **Data goes to stdout; everything else goes to stderr.** This includes prompts, notices, warnings and errors. `pash ls -1 /work | grep git` works.
- **Prompts never hang a pipeline.** They read from the controlling terminal (`/dev/tty`, `CONIN$` on Windows), not stdin, the way `ssh` and `gpg` do. A pipe on stdin therefore still allows a password prompt. With no controlling terminal the command exits with code 4 instead of waiting forever.
- **Destructive commands** (`rm`, `profile delete`, plaintext export) ask for confirmation on a TTY, before any lock is taken or password asked. They require `--yes` otherwise. `rm -f` is consent given in advance.
- **For a person or for a pipe.** On a terminal, lists go in columns and the interactive shell shows each result's `$N`. Into a pipe they come one per line, plain. `cat ENTRY FIELD` prints the bare value, for scripts. Vault data shown on a terminal goes through `console::EscapeControls`, so it can never drive the terminal.

### 4.6 Secrets in the UI

- `cat` masks fields marked sensitive (`******`) unless `--show` is given. This replaces the old `more`. `cat ENTRY FIELD` prints the bare value, and a sensitive one needs `--show`: a mask is useless to a script. The note is never masked: secrets belong in fields.
- `find -a` searches field values and notes too, but never sensitive values, so it cannot confirm a guess.
- `edit ENTRY FIELD` with no value asks for one: hidden and twice for a sensitive field. `--stdin` reads it from the next line of standard input instead, so a script never puts a secret in argv. The `edit` form never shows a sensitive value either: Enter asks for a new one, hidden and only once, since the form asks before it saves anything, and `v` shows the old one on the alternate screen (§8.6).
- **The clipboard.**
  - `clip --entry ENTRY [--field FIELD]` (alias `copy`) copies a field, by default the first sensitive one. `clip $N` copies a result, such as a password from `generate` or a multiline note from `cat`. The shell treats a single result as text even when it starts with a dash, as PEM headers do. History keeps the reference. Literal text in `clip TEXT` stays in history. `clip --clear` clears the clipboard now.
  - The backends are the Windows clipboard (kept out of the clipboard history and cloud sync), `pbcopy`, `wl-copy`, `xclip` and `xsel`, and last OSC 52 on a terminal. `PASH_CLIPBOARD` chooses (§4.2).
  - After `clipboard-clear` seconds (default 30), the clipboard is cleared, but only if it still holds what pash put there. A one-shot pash is about to exit, so pash always starts itself detached as `pash --internal-clear-clipboard`. That helper gets a random key and the keyed hash of the text (BLAKE2b, `algo::KeyedHash`) on stdin, never the text and never in argv. It reads the clipboard after the delay and clears it only if the hash still matches.
  - Clearing copies an empty text. `wl-copy --clear` and `xsel --clear` drop only one side of a mirrored clipboard: on WSLg the Windows clipboard puts the text right back.
  - OSC 52 is write-only, so pash cannot tell what it holds later, and never clears it.
- **Results `$0`–`$9`** hold the paths of the last `ls` or `find`, the passwords of the last `generate`, or, with `cat.results = true`, the values of the last entry `cat` showed, as PassBashPro's `$0`–`$9` did. Values live in wiped memory, and are wiped by `flush`, `lock`, auto-lock, a profile switch and exit. Completion never expands them, and the history keeps the `$N` that was typed, never what it stood for.

### 4.7 REPL

- **Banner:** the REPL starts with the compact PassBash logo in a rainbow that stands still, with the version, the copyright, the data home and the plugins loaded beside it (below it in a narrow window), then how to get help and leave. It is drawn on the terminal, never into a redirected stdout, plain where there are no colors, and left out with `--quiet` or `banner = false`.
- **First run:** with no profile, the REPL offers to create one: a yes-or-no question, the name (the one given with `-u`, `PASH_USER` or `default-profile` offered), then `profile create` as if typed, so the password is asked twice. Saying no ends the shell with `no profile found`, as a one-shot command does.
- **Prompt:** `<profile>:<cwd>$ `, colored when allowed.
- **Unlocking:** the vault stays locked until the first command that needs `Read`, or until `unlock`. With `unlock-at-start = true` the REPL asks at once, and then a wrong password or Ctrl-C ends it. Commands that need no vault (`help`, `profile list`, `generate`) never ask.
- **Line editing:** Emacs-style keys, history on ↑/↓, Ctrl-C clears the line, Ctrl-D on an empty line exits, Ctrl-L clears the screen (the console's line editor, §8.5).
- **Tab completion** works like bash: the common prefix first, then a list on the second Tab. It completes command names, option names, and argument values by kind: vault paths (only while unlocked), fields, profiles, files, choices and `$NAME` (§9.9).
- **History** is kept in memory only, never on disk, because command lines can contain entry names and values. Lines starting with a space are not recorded (like bash `HISTCONTROL=ignorespace`). `history -c` clears it.
- **Results `$0`–`$9`:** `ls`, `find` and `generate` keep the first ten items of their lists. With `cat.results = true` (off by default), `cat ENTRY` keeps the first nine fields in `$0`–`$8`. Both `cat ENTRY` and `cat -n ENTRY` store the original note in `$9` or clear that slot if absent. Selecting fields leaves all slots unchanged. On a terminal the interactive shell shows each one's number; `cat $2` uses result 2. A list of N items replaces `$0`–`$N-1` only, so the rest of a longer list stays, and an empty list changes nothing. When a result's node is removed or moved, its number becomes a gap, and using it is an error, never another node: the others keep their numbers. `flush` (alias `fl`) forgets them all.
- **Variables:** `set NAME VALUE` sets a shell variable, `unset NAME` removes it, and `set` lists them. They live in memory only, are never given to other programs, and end with the shell. `$NAME` and `${NAME}` expand them, outside single quotes.
- **Expansion** produces exactly one argument, so values containing spaces are not split, which fixes a PassBashPro bug. An unknown `$N` or `$NAME` is an error, so a `$` typed in a value is never silently dropped: write `\$` or `'...'` for a literal one. A `$` followed by anything but a digit, a letter, `_` or `{` stays as it is.
- **Auto-lock:** after `auto-lock` minutes idle (default 10), the REPL wipes the key, the decrypted vault and `$0`–`$9`. The line typed so far is kept, and the next vault command prompts again. The current group and the variables stay. A command that waits for keys (the `edit` form) gives up after the same time, saves nothing, and asks for the lock (`Session::RequestLock()`).

---

## 5. Permission and session model

### 5.1 Access levels

Every command declares a **minimum** access level. An invocation may raise it after parsing its arguments (`Command::Required(args)`, §9.8): for example `gen` needs `None`, but `gen --set ENTRY FIELD` needs `Write`.

| Level | The host guarantees | The command can reach | Examples |
|---|---|---|---|
| `None` | nothing | console, services | `help`, `version`, `gen`, `plugins`, `profile list`, `profile create` |
| `Profile` | a profile is resolved without requiring an unlock | `GetProfile()`: profile directory and encrypted files | `git sync`, `git status` |
| `Read` | the vault is unlocked | `GetVault()`: a `const core::Vault&` | `ls`, `cat`, `tree`, `find`, `clip --entry ENTRY` |
| `Write` | the vault is unlocked and a transaction is open | `EditVault()`: a `core::Vault&` | `mkdir`, `touch`, `rm`, `mv`, `edit`, `gen --set`, `git merge` |

Levels are ordered: `None < Profile < Read < Write`. Each one implies the levels below it.

### 5.2 Command flags

| Flag | Effect |
|---|---|
| `Reauth` | Always re-enter the master password, even if already unlocked (`profile passwd`, `profile delete`, plaintext `export`) |
| `Destructive` | Confirm on a TTY, otherwise require `--yes` |
| `Interactive` | Needs a TTY: the `edit` form, and `edit ENTRY FIELD` without a value. Fails with exit code 4 otherwise, before any password is asked for. |
| `ReplOnly` | Meaningless one-shot (`cd`, `exit`, `lock`). Fails with a usage error outside the REPL. |
| `ModifiesFiles` | At `Profile` level, take the **exclusive** lock (`git init`, `commit`, `sync`, a change of remote) |
| `EntryScoped` | Offered in a nested shell scoped to an entry (§5.7) |
| `Hidden` | Not listed by `help` |

### 5.3 The dispatcher

The same pipeline runs a one-shot command and every REPL line:

```mermaid
sequenceDiagram
    autonumber
    actor U as User
    participant D as Dispatcher (shell)
    participant C as Command (plugin)
    participant S as Session (shell)
    participant V as core::VaultStore
    U->>D: pash -u alice cat /work/github
    D->>D: resolve "cat" in registry (unknown → hint, exit 2)
    D->>D: check flags vs mode (ReplOnly / Interactive)
    D->>D: parse args against the spec kept since registration (usage error → exit 2, never prompts)
    D->>C: Required(args)
    D->>S: Ensure(max(Info().access, Required(args)))
    S->>S: resolve profile, take shared lock
    S->>U: master password? (/dev/tty)
    S->>V: Open(pash.db, password) → Argon2id → AEAD open
    D->>C: Run(Context granting Read, args)
    C-->>D: ExitCode::Ok
    D->>S: release lock, wipe key and vault (one-shot)
    D-->>U: exit 0
```

1. **Resolve the command** by name or alias. An unknown name gets a hint and exit code 2.
2. **Check flags against the mode.** `ReplOnly` outside the REPL is a usage error. `Interactive` without a TTY gives exit code 4.
3. **Parse.** The shell parses the arguments against the spec the command declared once, at registration (`Command::Define`, §9.9), and checks types, ranges, choices and counts. No plugin code runs while parsing. `--help` and usage errors end the dispatch here, before any password prompt.
4. **`Session::Ensure(need)`**, where `need = max(Info().access, cmd.Required(args))`:
   - **Profile resolution:** in the REPL, its current profile, chosen at start or with `profile use`; that choice beats `-u` from then on. Otherwise `-u`, then `PASH_USER`, then `default-profile` in `.pash.conf`, then the only existing profile. Otherwise exit 1 with the list of profiles and a hint. At start-up the REPL asks which profile when several fit.
   - **Lock:** shared for `Profile` (no `ModifiesFiles`) and `Read`; exclusive for `Write` and `ModifiesFiles`. The lock is on `pash.lock` (§6.7); if it can't be taken within a short timeout, exit 5.
   - **Unlock** (when `need ≥ Read` and the vault isn't unlocked, or `Reauth` is set) goes through the unlock-source chain (§5.4) and `VaultStore::Open` under the lock. `Reauth` always opens from disk again; it never compares against the cached key (§6.5).
   - **Stale check:** if the vault is already unlocked (REPL), `VaultStore::Refresh` under the lock:
     - `Unchanged`: carry on.
     - `Reloaded`: another process saved with the same password. The cached key reloaded the vault, and the session re-checks its cwd and `$N` results: a cwd that is gone moves up to the nearest group that exists, with a notice, and a gone result leaves a gap.
     - `NeedsPassword`: the password changed elsewhere. Re-prompt and `Open`.
5. **Build the `Context`** with exactly `need`. Its accessors check the level and throw `sdk::AccessDenied` on violation. The dispatcher reports that as a bug in the plugin, because the declared level was wrong.
6. **Run inside a `core::Transaction`**, for `Write`:
   - It snapshots the vault (a deep copy; vaults are small) and records `Revision()`.
   - Run the command.
   - **On failure or exception:** the transaction rolls back. The vault is never left half-modified.
   - **On success:** if `Changed()`, call `VaultStore::Save` while still holding the exclusive lock (§6.6), and commit only once it is saved; a failed save rolls back too, so the vault in memory never holds what is not on disk. A `SaveResult::backupError` becomes a warning. A `ConflictError` means something other than pash wrote the file; nothing is saved, and the command exits with code 5.
   - **After the save,** the session re-checks its cwd and `$N` against the vault, as after a reload: a command may have removed or moved the current group.
7. **Release the lock.** In one-shot mode, wipe the key and the decrypted vault, then exit.

**Saving happens after every successful `Write` command.** There is no `save` command and no "unsaved changes" state. Edits can't be lost to a crash or to `git pull`, both of which were real data-loss paths in PassBashPro.

### 5.4 Where the master password comes from

`Session` asks an ordered chain of `UnlockSource`s. The first one that produces a password wins:

1. **Already unlocked**: the REPL key is cached (skipped for `Reauth`).
2. **`--password-fd N` / `--password-stdin`**: for scripts.
3. **`password-command`** in `.pash.conf`: its stdout is the password. Examples are `secret-tool lookup pash alice` and `security find-generic-password -w …`.
4. **TTY prompt** on the controlling terminal, hidden input, up to 3 attempts.
5. Otherwise exit with code 4 (`NeedsInteraction`).

A plain `PASH_PASSWORD` environment variable is deliberately **not** supported. Child processes such as `git` inherit the environment, and it shows up in `/proc/<pid>/environ`.

The chain is an interface, so a future key-caching agent (like `ssh-agent`) can be inserted at position 2 without touching commands (§15).

### 5.5 Concurrency

- **The lock file is separate.** `pash.db` is replaced on every save by a rename, so it can't be the lock target. Advisory locks use `flock` on POSIX and `LockFileEx` on Windows.
- **Readers take a shared lock.** On Windows this also keeps a writer from replacing a file that is being read.
- **The REPL holds no lock while idle.** Before each vault command it checks the header `generation` (step 4), so changes made by another `pash` process or by `git sync` are picked up.
- **`git` takes the lock each subcommand needs.** `status`, `log` and showing the remote only read, so they take the shared lock (and pass `--no-optional-locks` to git). `init`, `commit`, `sync` and a change of remote take the exclusive one (`ModifiesFiles`), and `merge` has `Write`. So no pash process saves in the middle of a pull, and the next vault command reloads through the stale check. The exclusive lock is held while git talks to the network, so another pash process waits for it, and after 3 s it is "in use" (exit 5).

### 5.6 What "non-login" means

There is no login step any more. "Logging in" was really two things, and pash keeps them apart:

- **choosing a profile**: `-u`, `PASH_USER`, `default-profile`, or the only profile;
- **unlocking the vault**: done just in time, and only when the command needs `Read` or higher.

So `pash gen -n 5`, `pash help`, `pash profile list` and `pash git sync` never ask for a password. `pash cat /work/github` asks once and exits. The REPL unlocks at the first command that needs the vault, or at start with `unlock-at-start = true` in `.pash.conf`, and keeps the key until `lock`, auto-lock or exit.

### 5.7 `edit`: one field at a time, or a form

`edit` (alias `mod`) is a plugin with `Write` access. Every form takes its entry through `sdk::arg::EntryOrScope`, creates a missing entry when it sets something (its group must exist), and checks everything before it asks for anything.

**One-shot**, for scripts and quick changes. A field is named, or given by its position from 0 (§6.1):

| Form | Does |
|---|---|
| `edit ENTRY FIELD VALUE [-s\|-p]` | Replace the value, or add the field at the end; `-s`/`-p` mark it sensitive or not, otherwise a new field's name decides (§6.1) |
| `edit ENTRY FIELD [-s\|-p]` | Ask for the value: hidden and twice if sensitive, otherwise starting from the old one. On an existing field, `-s`/`-p` alone only change the mark |
| `edit ENTRY FIELD --stdin` | The value is the next line of standard input, after `--password-stdin`'s (`Services::ReadInputLine()`) |
| `edit ENTRY FIELD -d` / `-r NAME` / `-m N` | Delete, rename in place, move to position N |
| `edit ENTRY -n [TEXT]` | Set the note; `''` removes it. Without TEXT, the text area, or all of standard input with `--stdin` |

`Command::Flags()` adds `Interactive` to the forms that ask, so without a terminal they stop with exit code 4 before the master password is asked for.

**The form.** `edit ENTRY` alone shows the entry in a `console::ListView` (§8.5) that the plugin drives:

```
edit /work/github (not saved)
❯ 0* password  ******
  1  user      tony

  Recovery codes are in
  the safe.
j/k select  J/K move  e edit  a add  d delete  r rename
s sensitive  g generate  v show  n note  q done  Ctrl-C discard
```

- **Keys:** `j`/`k` and the arrows select a field, or the note below them; `J`/`K`, Alt or Shift with the arrows move it. `e` or Enter edits (a sensitive value hidden, and asked once: unlike a one-shot `edit`, nothing is saved before the form asks), `a` adds after the selection, `d` deletes, `r` renames, `s` toggles sensitive, `g` puts a new password in (`algo::GeneratePassword`), `v` shows a sensitive value (`console::Reveal`), and `n` edits the note.
- **A draft:** every change is made to a copy of the entry, in wiped memory; a changed field has a `*`. `q` (or Esc) asks Save, Discard or Keep editing; Ctrl-C asks before discarding. Saving writes the whole entry at once (`Vault::ReplaceFields()`, `Vault::SetNote()`) in the command's transaction, so it is all or nothing. A new entry is created only then.
- **Questions in place:** value and name prompts are transient (`PromptOptions::transient`): the view is erased while one asks, and comes back after it, so the screen holds only the form, and at the end one line, such as "saved /work/github". A refused answer shows on the status line.
- **The lock:** the command holds the vault for writing while the form is open, so other pash processes wait for `kLockTimeout` and then give up with "the vault is in use". The form does not sit on it forever: after `auto-lock` minutes without a key (`Context::IdleTimeout()`), even in the middle of a question, it saves nothing and calls `Session::RequestLock()`. The dispatcher locks the session once the command's lock and transaction are gone.
- A terminal without escape sequences cannot draw the form; `edit` says so, and points to the one-shot forms.

**Nested shells** stay an SDK service for plugins (`Services::RunNested()`), though no bundled command opens one: a REPL scoped to an entry, offering only the commands flagged `EntryScoped`.

- **Optional `ENTRY`:** those commands take their entry through `sdk::arg::EntryOrScope`, so the positional is optional inside the scope. Inside a scope the parser leaves an optional leading `ENTRY` positional to the scope, the same rule completion uses, so `cat password` means `cat /work/github password`.
- **Same machinery:** each nested line goes through the normal dispatcher, so it gets the same parsing, permissions, transaction and autosave.
- **No lock held across the nesting.** The dispatcher releases the outer command's lock before `RunNested`, so a command with `Write` access cannot call it. Each nested line takes its own lock, and the stale check runs as usual. A nested write would otherwise wait for an exclusive lock this very process holds as shared, because locks conflict between handles even within one process (§6.7).
- **`exit` returns to the outer REPL.** It does not quit pash.

### 5.8 Security posture and hygiene

- **Trust model:** access levels are an API contract, **not a sandbox**. A plugin is in-process native code and could read memory directly. Protection comes from loading only trusted plugins (§9.7). The SDK's job is to make honest plugins hard to get wrong.
- **Only the host prompts for the master password.** The key and the `Session` implementation never leave the executable. Plugins never see the key.
- **Wiping:**
  - The password is read into an `algo::SecureString` and wiped right after the KDF.
  - The derived key is an `algo::Key`, held in a `SecureBuffer`: its own pages, `mlock`-ed on a best-effort basis, kept out of core dumps on Linux, and wiped with `crypto_wipe` (§7).
  - Both are wiped on `lock`, auto-lock, profile switch and exit.
- **Process hardening at startup:**
  - `setrlimit(RLIMIT_CORE, 0)`.
  - `prctl(PR_SET_DUMPABLE, 0)` on Linux.
  - `umask(077)` before creating any file.
  - On Windows, `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)`.
- **Known limitation:** decrypted values live in `std::string`s inside `core::Vault`. Their copies and reallocations can't be guaranteed wiped. A secure allocator for field values is a possible later improvement.

---

## 6. Core: data model and storage

Implemented (Phase 1). The headers in `pash/core/include/pash/core/` are the reference; this section summarises them. Core knows nothing about users, profiles, the shell or terminals. It gives one way to view and change vault data, and the storage operations the shell's profile management is built from (§6.5).

| Header | Contents |
|---|---|
| `Vault.h`, `Node.h` | The model: `Vault`, `Group`, `Entry`, `Field`, `Walk` |
| `VaultPath.h` | Paths (§6.2) |
| `Names.h` | Name and value rules, `GuessSensitive`, `kMaxDepth` |
| `Transaction.h` | Snapshot, commit, rollback |
| `Codec.h` | Plain XML (§6.3) |
| `VaultStore.h` | One vault directory: `VaultStore`, `UnlockedVault`, `VaultHeader` (§6.4, §6.5) |
| `Files.h`, `FileLock.h` | `ReadFile`, `WriteFileAtomically` (§6.6), `FileLock` (§6.7) |
| `Legacy.h` | The PassBashPro dump reader (§6.8) |
| `Error.h` | The error types below |

### 6.1 Model

```cpp
namespace pash::core {

struct Field { std::string name, value; bool sensitive = false; };

class Node {                 // a Group or an Entry; read-only for everyone but Vault
    NodeKind Kind() const;   const std::string& Name() const;   // "" for the root
    const Group* Parent() const;   VaultPath Path() const;
    const Group* AsGroup() const;  const Entry* AsEntry() const;  // instead of dynamic_cast (§9.4)
};
class Group final : public Node {   // Children(): groups first, then entries, each by byte-wise name
    NodeRange Children() const;  const Node* Child(std::string_view name) const;
};
class Entry final : public Node {   // PassBashPro's <Item>
    std::span<const Field> Fields() const;                         // order is meaningful (replaces `weight`)
    std::optional<std::size_t> IndexOf(std::string_view selector) const;   // "password", or "2" (from 0)
    const Field* FindField(std::string_view selector) const;   const Field& GetField(std::string_view selector) const;
    const std::string& Note() const;                               // free text, "" for none
};

class Vault {                // copyable (deep), movable; nothing is thread-safe
    // viewing
    const Group& Root() const;   const Node* Find(const VaultPath&) const;
    const Node& Get(const VaultPath&) const;   const Group& GetGroup(…) const;   const Entry& GetEntry(…) const;
    const Field& GetField(const VaultPath& entry, std::string_view selector) const;
    void Walk(const VaultPath& from, const Visitor& visit) const;   // preorder; Continue / SkipChildren / Stop
    // editing: every change goes through one of these
    void CreateGroup(const VaultPath&, bool parents = true);   void CreateEntry(const VaultPath&, bool parents = true);
    void Remove(const VaultPath&, bool recursive = false);
    VaultPath Move(const VaultPath& source, const VaultPath& targetGroup);
    void Rename(const VaultPath&, std::string_view newName);
    void SetField(const VaultPath& entry, std::string_view selector, std::string value, std::optional<bool> sensitive = {});
    void RemoveField(…);   void RenameField(…);   void MoveField(…, std::size_t index);   void SetSensitive(…);
    void ReplaceFields(const VaultPath& entry, std::vector<Field> fields);   // all at once: the edit form
    void SetNote(const VaultPath& entry, std::string note);                  // "" removes it
    void Merge(const Vault& source, const VaultPath& into);   // for import and import-legacy
    std::uint64_t Revision() const;   // rises on every real change
};

class Transaction {          // Transaction(Vault&); Changed(); Commit(); Rollback(); rolls back on destruction
};

} // namespace pash::core
```

**Viewing and editing.** Commands with `Read` access get `const Vault&` and can reach everything through const references. Commands with `Write` access get `Vault&`, and every change is a `Vault` method addressed by a `VaultPath` plus, for fields, a selector: a field name or its position. This single place:

- validates every name and value;
- leaves the vault untouched when a call throws. The one exception is an allocation failure inside `Merge`, which the shell's transaction covers;
- raises `Revision()` for real changes only, so setting a value that is already there does not cause a save;
- wipes field values and notes on a best-effort basis when they are overwritten or removed, when an entry is destroyed (which covers snapshots, reloads, auto-lock and profile switches), and when an entry's field storage grows.

**Positions.** A selector made only of ASCII digits is a field's position, counting from 0 like every index in the C++ API and like the results `$0`–`$9`: `cat` shows the positions on a terminal, and with `cat.results = true` the value at position 2 is also `$2`. A position names only an existing field, so it never creates one. PassBashPro's edit mode addressed fields by an id in the same way (§12.3).

**The note.** An entry has one optional note: free text of any number of lines, under the rules of a field value. It is not a field: it has no name and no position, is never masked, is never a result, and `cat` shows it after the fields and a blank line. `find -a` searches it.

**Rules:**

- **Names** (`Names.h`): every vault the model accepts must encode and decode losslessly, so a vault can always be saved and opened again.
  - Group and entry names must not be empty, must not be `.` or `..`, and must not contain `/`.
  - They must be valid UTF-8 and contain no control characters (C0, DEL or C1).
  - Sibling names are unique across groups and entries. Comparison is exact (case-sensitive).
  - Field names follow the same rules, except that `/` is allowed. They must not be made only of digits, which is a position. Legacy import renames such a key `1` to `#1` and reports it.
  - Field values and notes are valid UTF-8 with no control characters other than tab and line breaks. The proposed `archive` plugin would handle binary data.
- **Depth:** no node's path has more than `kMaxDepth` (64) segments. `CreateGroup`, `CreateEntry`, `Move`, `Merge` and the readers all enforce this.
- **Creating entries:** an entry can be created only inside a group. PassBashPro could create a group under an item; that bug is fixed here.
- **Moving:** `Move` rejects name clashes, and moving a group into itself or one of its descendants.
- **Merging:** groups with the same name merge. An entry clash, or a group/entry clash, is refused **before anything changes**.
- **Sensitive fields:** a new field is sensitive when its name contains `password|passwd|pwd|pin|token|secret|key`, ignoring ASCII case, and the caller didn't decide. Masking too much is the safe failure, so "shipping" counts. PassBashPro used the same substring regexes but only checked the first three because of a count bug. After creation the flag only changes explicitly.
- **References:**
  - A `const Node&` stays valid until that node or an ancestor is removed, or the vault is assigned to or destroyed.
  - `Children()` is invalidated by any insertion, removal or rename in that group.
  - Field pointers and spans are invalidated by any change to that entry's fields.
  - Rolling a transaction back replaces the whole tree.
- **Errors:** every failure throws a type derived from `core::Error`. Messages quote paths and names with control characters escaped, and never contain field values.

  | Error | Exit code |
  |---|---|
  | `NotFound`, `AlreadyExists`, `InvalidName`, `InvalidValue`, `NotAGroup`, `NotAnEntry`, `NotEmpty`, `InvalidOperation` | 1 |
  | `AuthError` | 3 |
  | `FormatError` (with a line number for XML), `IoError` (with a `std::error_code`) | 1 |
  | `BusyError`, and its subclass `ConflictError` ("the vault changed on disk") | 5 |

  `InvalidOperation` covers root operations, moving a group into its own subtree, nesting too deep, and a vault too large to save. The dispatcher maps the exit codes.

### 6.2 Paths

`VaultPath` is an immutable, normalised list of segments, each a valid name. `VaultPath::Parse(text, base)` handles:

| Input | Meaning |
|---|---|
| `/` | root (PassBashPro used `./`) |
| `/work/github` | absolute |
| `github`, `./github` | relative to `base`, the session's cwd |
| `..`, `../x` | parent; `..` at the root stays at the root |
| `/work//github/` | the same as `/work/github`: repeated and trailing slashes are ignored |
| `$3` | REPL result 3, expanded by the tokenizer before parsing |

`ToString()` gives `/` or `/a/b`. When displayed, groups end in `/` (`/work/`) and entries don't (`/work/github`); the UI adds the slash, because a path alone doesn't know what it names. The cwd is always a group.

### 6.3 Payload codec

The decrypted payload of `pash.db` is plain XML. `export --plain` and `import` will use the same format:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<pash version="1">
  <group name="work">
    <entry name="github">
      <field name="username" value="tony"/>
      <field name="password" value="s3cret" sensitive="true"/>
      <note value="Recovery codes are in&#10;the safe."/>
    </entry>
  </group>
</pash>
```

**`EncodeXml(const Vault&) -> algo::SecureString`** writes it deterministically, in secure memory:
- children appear in `Children()` order and fields in their order;
- an entry's note comes after its fields, and only when it has one, so a vault without notes is still read by builds from before notes;
- `& < > "` are escaped;
- tab, LF and CR in values are written as character references, so they survive.

**`DecodeXml(std::string_view) -> Vault`** is a small strict reader written for pash. It doesn't use tinyxml2, which copies the whole input into a buffer it frees without wiping, accepts duplicate attributes, and cuts a value short at `&#0;`.
- **It accepts:**
  - an XML declaration (UTF-8 only), comments and a byte-order mark;
  - either quote style;
  - the five predefined entities and numeric references to valid XML characters.
- **It rejects**, with `FormatError` and a line number:
  - DOCTYPE, CDATA, processing instructions and text between elements;
  - unknown elements and attributes, and duplicate attributes;
  - a second `<note>` in an entry, a `<field>` after it, and a `<note>` without `value`;
  - duplicate names, and names or values the model refuses;
  - nesting deeper than `kMaxDepth`.
- **Literal whitespace:** as XML requires, a literal tab or line break inside an attribute reads as a space.
- **No recursion:** it keeps the open elements on its own stack.
- **No copies:** it decodes straight from the secure buffer the payload was decrypted into.

There is no codec interface. The container's format version (§6.4) already gates a future encoding.

### 6.4 Container format: `pash.db` v1

All integers are little-endian. The header (bytes 0–87) is plaintext and authenticated: the whole header is passed as associated data to the AEAD, so any change to its parameters is detected.

| Offset | Size | Field | Notes |
|---|---|---|---|
| 0 | 8 | magic | `PASHVLT\0` |
| 8 | 2 | format version | `1` |
| 10 | 1 | KDF id | `1` = Argon2id |
| 11 | 1 | AEAD id | `1` = XChaCha20-Poly1305 |
| 12 | 4 | KDF memory (KiB) | default 65536 (64 MiB) |
| 16 | 4 | KDF passes | default 3 |
| 20 | 4 | KDF lanes | default 1 (Monocypher's Argon2 is single-threaded) |
| 24 | 16 | salt | random; new on every password change |
| 40 | 16 | generation | random; new on every save, used for stale detection (§5.3) |
| 56 | 24 | nonce | random; new on every save |
| 80 | 8 | payload length | ciphertext length in bytes, at most 256 MiB |
| 88 | n | ciphertext | XChaCha20 of the payload |
| 88+n | 16 | tag | Poly1305 MAC |

- The key is `Argon2id(password, salt, memory, passes, lanes)`, 32 bytes.
- A tag mismatch gives `AuthError`: **"wrong password or corrupted vault"**. Telling the two apart without the key is impossible by design.
- These give `FormatError`, all checked before any memory is allocated:
  - a bad magic number ("not a pash vault");
  - an unknown version ("unsupported vault version N") or an unknown algorithm id;
  - a payload length that doesn't match the file size;
  - KDF parameters outside algo's limits (§7: 2 GiB, 10 passes, 64 lanes), so a damaged or crafted header can demand at most 2 GiB and about 15 seconds.
- The KDF parameters are stored in the file, so they can be raised later (`profile passwd --rehash`) without breaking older files.
- Version 1 readers reject any version other than 1. A future version 2 adds a reader alongside, not instead.
- The container code is private to core; `VaultStore` is its only user. Reading and writing standalone `.db` files for `import` and `export` waits until the SDK can supply their passwords, because only the host prompts (§5.8).

### 6.5 Storage API

`VaultStore` is one vault directory. It is the building block for the shell's profiles: the shell maps a profile name to a directory, and every profile operation is a sequence of the calls below. `VaultStore.h` and `FileLock.h` are for the shell only. Plugins see a `Vault`, never a store, a lock or a key.

```cpp
namespace pash::core {

struct VaultHeader { algo::KdfParams kdf; std::array<std::byte, 16> salt, generation; };
struct VaultInfo   { VaultHeader header; std::uintmax_t size; std::filesystem::file_time_type modified; bool hasBackup; };
enum class RefreshResult { Unchanged, Reloaded, NeedsPassword };
struct SaveResult  { std::string backupError; };   // a warning: the save itself succeeded

class UnlockedVault {        // move-only; destroying it wipes the key (lock, auto-lock, profile switch)
    Vault& GetVault();   const VaultHeader& GetHeader() const;   // the algo::Key is private to core
};

class VaultStore {           // <dir>/pash.db, pash.db.bak, pash.lock
public:
    explicit VaultStore(const std::filesystem::path& directory);   // made absolute and normalised
    bool Exists() const;
    VaultInfo Inspect() const;                                      // no password, no lock: `profile info`
    FileLock Lock(LockMode, std::chrono::milliseconds timeout) const;
    UnlockedVault Create(const FileLock& exclusive, const algo::SecureString& password, const algo::KdfParams& = {}) const;
    UnlockedVault Open(const FileLock& lock, const algo::SecureString& password) const;
    RefreshResult Refresh(const FileLock& lock, UnlockedVault&) const;
    SaveResult Save(const FileLock& exclusive, UnlockedVault&) const;
    SaveResult ChangePassword(const FileLock& exclusive, UnlockedVault&, const algo::SecureString& newPassword,
                              std::optional<algo::KdfParams> = {}) const;   // `profile passwd [--rehash]`
    void Destroy(const FileLock& exclusive) const;                  // `profile delete`
};

} // namespace pash::core
```

- **Locks as proof.** Every operation that touches the vault takes the `FileLock` from `Lock()`. It must be held, be this store's lock file, and be exclusive where the operation writes. A wrong token is a bug in the caller and throws `std::logic_error`.
- **`Create`** throws `AlreadyExists` if `pash.db` exists. The shell creates the directory, with mode 0700.
- **`Open`** is also how a password is re-checked for `Reauth`. Under the lock, it reads the file and derives the key again. A cached key would still accept the old password after another process changed it, and it couldn't serve `profile delete OTHER`.
- **`Refresh`** is the stale check of §5.3:
  - `Unchanged`: nobody saved since this process last read or wrote the file.
  - `Reloaded`: someone saved with the same salt and KDF, and the cached key opened the new file. In-memory data is replaced; there is none unsaved, because pash saves after every command. The caller re-checks its cwd and `$N` results, which may be gone.
  - `NeedsPassword`: the salt or KDF changed, or the cached key no longer opens the file. The vault is left untouched, and the shell prompts and calls `Open`.
- **`Save`** is the sequence in §6.6. If the file on disk is not the one this vault was read from (a different generation), or has disappeared, it throws `ConflictError` (exit 5) and writes nothing. With every pash writer holding the exclusive lock, this means something else wrote it, such as a manual `git checkout`.
- **`ChangePassword`** draws a new salt and, with `--rehash`, new KDF parameters, which are checked first. Afterwards it **deletes `pash.db.bak`**, so no backup is left under the old, possibly leaked password. Copies in git history are out of reach, which is documented to users.
- **Deleting a profile:**
  1. Take the exclusive lock and call `Destroy()`, which removes `pash.db` and `pash.db.bak`. Late arrivals then get a clean `NotFound`.
  2. Release the lock.
  3. Remove the directory. On Windows a directory can't be removed or renamed while the lock file inside it is open, so `profile rename` also releases the lock first.

### 6.6 Atomic save

`WriteFileAtomically(file, bytes)` (`Files.h`):

1. Write `<name>.<16 random hex digits>.tmp` in the same directory, created exclusively, mode 0600 and close-on-exec. Flush it: `fsync`, `F_FULLFSYNC` on Apple, or `FlushFileBuffers`.
2. Replace atomically: `rename` on POSIX, `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` on Windows. On Windows, `ACCESS_DENIED` and `SHARING_VIOLATION` are retried for about two seconds, because antivirus scanners, the indexer and sync clients briefly hold files open.
3. On POSIX, `fsync` the directory, on a best-effort basis: the replacement has already happened.

A failure before step 2 throws `IoError`, removes the temporary file and leaves the target untouched. `ReadFile` opens files on Windows with every sharing flag, so a writer can still replace a file that is being read.

`VaultStore::Save`:

1. Read `pash.db` **once**. Its generation must equal the vault's, otherwise `ConflictError`.
2. Encode and seal the vault with a new nonce and generation. If the XML exceeds 256 MiB, throw `InvalidOperation`.
3. Write the bytes read in step 1 to `pash.db.bak` atomically. A failure here is a warning in `SaveResult`, not an error.
4. Write `pash.db` atomically. This is the commit point. The in-memory header changes only after it.
5. Remove stale `pash.db*.tmp` files left by crashes. The exclusive lock guarantees no other pash process is writing one.

A crash at any point leaves either the old or the new `pash.db`, never a truncated one. A crash between steps 3 and 4 leaves `.bak` equal to `pash.db`, which is harmless. PassBashPro truncated `data` in place, and `remaster` wrote `config` and `data` as two non-atomic steps.

### 6.7 File locking

`FileLock::Acquire(path, LockMode::Shared | LockMode::Exclusive, timeout)` is an RAII advisory lock on `pash.lock`: `flock` on POSIX, `LockFileEx` on Windows. It polls until the timeout, then throws `BusyError`. It has `Release()`, `Held()`, `Mode()` and `Path()`.

- **Inheritance:** the descriptor is close-on-exec, and the Windows handle is not inheritable. Child processes, such as `git` and the background helpers it may leave running, never keep the lock alive.
- **Identity:** on POSIX, after locking, the descriptor is compared with the path (`fstat` against `stat`). If the file was deleted or replaced while we waited, we start over on the live file, so two processes never both believe they hold the lock. On Windows the lock file is opened without `FILE_SHARE_DELETE`, so it can't be deleted while held.
- **Missing directory:** gives `NotFound`.
- **One process:** locks conflict between handles even inside one process. A second, conflicting `Acquire` waits until the timeout, so the shell releases its lock before a nested REPL (§5.7).
- **Network filesystems:** `flock` is unreliable on NFS (§14).

The shell decides which mode each command needs (§5.3). Core only provides the mechanism.

### 6.8 Importing from PassBashPro

**Status.** Core can parse a legacy plaintext XML dump. The proposed `import-legacy` command is not shipped. Keep encrypted legacy profiles intact. There is no reason to create a plaintext dump just to try pash.

The reader in `Legacy.h` handles the format described in [Appendix A](#appendix-a-passbashpro-plaintext-dump). It has no support for PassBashPro's encrypted files. The proposed plugin would request `Write` access and use `Vault::Merge` inside the dispatcher's transaction. Schema mapping and tinyxml2 stay private to core.

```cpp
namespace pash::core::legacy {
struct LegacyImport { Vault vault; std::vector<std::string> notes; };   // notes: repairs made
LegacyImport ParsePlainXml(std::string_view xml);                     // FormatError with path and line
LegacyImport LoadPlainXml(const std::filesystem::path& file);         // at most 64 MiB
}
```

How the dump maps to the new model:

| PassBashPro | pash |
|---|---|
| `<Group name=".">` (root) | root group |
| `<Group name>` | group |
| `<Item name>` | entry |
| `<Entry key value weight>` | field; fields are sorted by (`weight`, `key`) and kept in that order |

Sensitivity is guessed from the field names, the same way as for new fields.

**Duplicate keys** are renamed `key (2)`, `key (3)` and so on, and each rename is noted. PassBashPro's `setk` never checked that keys are unique (`PassBashPro/src/exec/editor/EditorAux.cpp`). A key made only of digits, which pash reads as a position, becomes `#1`, also noted. Everything else the model can't represent is rejected, and the message names the path and line:
- an `<Item>` that contains a `<Group>` (the old bug): move it out in PassBashPro and dump again;
- invalid names or keys;
- text that is not UTF-8.

A dump typed into a Windows console with a non-UTF-8 code page has to be converted first. A future plugin could transcode the text before calling `ParsePlainXml` (§14, risk 11).

There is no automatic migration. `ProfileStore` still recognises a directory holding PassBashPro's `config` and `data` files, but only to print a hint that points to `import-legacy`.

---

## 7. Algo: cryptography

Implemented (Phase 1). The headers in `pash/algo/include/pash/algo/` are the reference; this is a summary:

```cpp
namespace pash::algo {

// ---- secure memory (SecureBuffer.h, SecureString.h, Key.h, Wipe.h) ----
class SecureBuffer;   // fixed size, move-only; Clone(), Span(), IsLocked(), Clear(); constant-time ==
class SecureString;   // growable UTF-8 text in a SecureBuffer: Append(), Truncate(), View(), Bytes()
class Key;            // exactly 32 bytes; Random(), FromBytes() (tests), Clone(), Bytes(); empty when moved from
void SecureWipe(void* data, std::size_t size) noexcept;

// ---- randomness (Random.h) ----
void RandomBytes(std::span<std::byte> out);   // getrandom / arc4random_buf / BCryptGenRandom

// ---- key derivation (Kdf.h) ----
inline constexpr std::size_t kSaltSize = 16;  // what pash uses; Argon2 accepts 8 and more
struct KdfParams { std::uint32_t memoryKiB = 65536, passes = 3, lanes = 1; };
void ValidateKdfParams(const KdfParams&);     // Argon2 rules + sanity limits: 2 GiB, 10 passes, 64 lanes
Key DeriveKey(const SecureString& password, std::span<const std::byte> salt, const KdfParams&);   // Argon2id

// ---- authenticated encryption (Aead.h) ----
inline constexpr std::size_t kNonceSize = 24, kTagSize = 16;
void Seal(std::span<std::byte> cipher, std::span<std::byte, kTagSize> tag, const Key& key,
          std::span<const std::byte, kNonceSize> nonce, std::span<const std::byte> ad, std::span<const std::byte> plain);
bool Open(std::span<std::byte> plain, const Key& key, std::span<const std::byte, kNonceSize> nonce,
          std::span<const std::byte> ad, std::span<const std::byte> cipher, std::span<const std::byte, kTagSize> tag);

} // namespace pash::algo
```

- **Primitives:** thin wrappers over Monocypher 4: `crypto_argon2` with `CRYPTO_ARGON2_ID` (version 0x13, no secret, no associated data), and `crypto_aead_lock` / `crypto_aead_unlock`. The AEAD is RFC 8439 ChaCha20-Poly1305 with XChaCha20, the same as libsodium's `crypto_aead_xchacha20poly1305_ietf`. Monocypher has no random-number generator, so `RandomBytes` uses the OS source directly.
- **Nonces:** the caller supplies them, because core needs the nonce inside the header that is the associated data. Core draws a fresh random 24-byte nonce for every save.
- **`Open`** returns false for a wrong key and for any change to the ciphertext, tag, associated data or nonce, and leaves the output untouched then. Exact in-place use is allowed; partially overlapping buffers are rejected.
- **Secure memory:** every `SecureBuffer` owns whole pages mapped from the OS (`mmap`, `VirtualAlloc`). They are locked into RAM on a best-effort basis (`mlock`, `VirtualLock`) and, on Linux, excluded from core dumps (`MADV_DONTDUMP`). Locking is per page and not reference-counted, which is why buffers never share pages. The Argon2 work area uses the same pages, and Monocypher wipes it.
- **Errors:** algo throws only standard exceptions: `std::invalid_argument` for bad sizes, parameters or an empty key, `std::bad_alloc`, and `std::system_error` from the RNG. Core catches them by type and turns them into `core::Error`s, for example `FormatError` for bad header parameters.
- **Sanity limits:** `ValidateKdfParams` allows at most 2 GiB, 10 passes and 64 lanes. That admits RFC 9106's first recommended option (2 GiB, one pass) and settings far stronger than the defaults. It also caps what a damaged or crafted header, say one pulled through git, can demand before the tag check fails: 2 GiB and about 15 seconds.
- **Debug builds** compile Monocypher with `-O2` (GCC and Clang): the default derivation takes about 0.13 s instead of 0.6 s unoptimised.
- PassBashPro's MD5 and XTEA are not carried over. Old data is imported as plaintext XML (§6.8), and the old `tea` file encryption is dropped.

---

## 8. Console: terminal I/O

Implemented in Phase 2 (§15). `pash::console` replaces PassBashPro's Windows-only `cnsl` library (`conio.h`, `SetConsoleCursorPosition`, `system("cls")`, …). It depends on no other pash component and links only the thread library, for the spinner.

| Header | Contents |
|---|---|
| `ConsoleIO.h` | `Console`: `Out()` for data, `Err()` for everything else, the controlling terminal (`GetTerminal()`, opened on first use, so commands that never prompt never touch it), the color depth of each stream and of the terminal, and whether non-ASCII glyphs can be shown. The shell makes one with `Console::Standard()` and passes it down through `sdk::Context`. **No globals.** |
| `Terminal.h` | `Terminal`: `ReadKey(timeout)`, `Write`, `Size()`, nesting raw mode (RAII `RawMode`), `ReadCookedLine` for terminals without escape sequences, `Suspend()`, `SetCursorVisible`. `OpenControllingTerminal()`, async-signal-safe `RestoreTerminal()`, `IsTty`, `InitializeTerminal`. |
| `Key.h`, `KeyDecoder.h` | `KeyEvent` (key, Shift/Alt/Ctrl, code point, pasted text) and the decoder of xterm input (§8.2) |
| `Text.h` | UTF-8, terminal cell widths, clusters, escape sequences, `EscapeControls` |
| `Style.h` | `Color` (16 colors, 256-color palette, RGB), `Style`, `ColorPolicy`, `ColorDepth`, `ResolveColor`, `Styled` for streams, `Paint` for strings, the shared `styles::*` |
| `Prompt.h` | PS1 expansion (§8.4) |
| `LineEditor.h`, `History.h` | The line editor and the multi-line text area (§8.5); in-memory history |
| `Prompts.h`, `Secret.h` | `ReadLine`, `ReadSecret`, `ReadSecretConfirmed`, `Confirm`, `Choose`, `EditText`, with `PromptOptions` (a timeout, transient); `SecretSink`, `SecretSinkFor`, `Mask`, `Reveal` (§8.6) |
| `ListView.h` | `ListView`: an inline list with a selection, a header and a footer, for `Choose` and forms (§8.5) |
| `Progress.h` | `Spinner` and `ProgressBar` (§8.7) |
| `Table.h` | `Table` (for `cat`) and `PrintTree` (for `tree`): aligned by display width, cells escaped |
| `Error.h` | `Error`; `InterruptedError` (Ctrl-C at a prompt, exit code 130); `NoTerminalError` (exit code 4); `TimeoutError` (no key within a prompt's timeout) |

`Console`, `LineEditor`, `Spinner` and `ProgressBar` keep their state behind a pointer to an implementation, so they can grow without changing the layout plugins see (§9.3).

### 8.1 The terminal

- **Which terminal:** the controlling terminal, `/dev/tty` on POSIX and `CONIN$`/`CONOUT$` on Windows, never stdin and stdout (§4.5). Prompts therefore work while stdin is a pipe. Without a controlling terminal they throw `NoTerminalError`, which the dispatcher reports with exit code 4. The REPL edits on the terminal only when stdin is one too; otherwise it reads lines with `std::getline`, which is how scripts feed pash.
- **Raw mode on POSIX** clears `ECHO ICANON ISIG IEXTEN` and `BRKINT ICRNL INPCK ISTRIP IXON INLCR IGNCR`, sets `CS8` and leaves output processing alone. Editors switch with `TCSADRAIN`, which keeps typeahead. Secret prompts switch with `TCSAFLUSH`, which discards it, as `getpass` does. The settings are read back to check that every change took. Bracketed paste is on while raw. One terminal object at a time may own raw mode.
- **Raw mode on Windows** turns line, echo and processed input off and virtual terminal input on (Windows 10 1809 and later), so the console sends the same xterm sequences as other platforms and one decoder serves them all. Output is converted to UTF-16 and written with `WriteConsoleW`; the width is that of the screen buffer, where conhost wraps.
- **Ctrl-C** arrives as a key, because `ISIG` is off. Readers turn it into `Interrupted` or `InterruptedError`.
- **Waiting:** `ReadKey` waits with `poll` (`select` on macOS, whose `poll` does not support devices and fails at once on a terminal) or `WaitForSingleObject`, until a deadline that serves both the caller's timeout (auto-lock) and the escape timeout. A lone ESC counts as a key only after 100 ms without a following byte. On POSIX a self-pipe written by the SIGWINCH and SIGCONT handlers wakes the wait and becomes `Key::Resize` or `Key::Resume`; Windows reports resizes as input events.
- **Restoring:** while the terminal is raw or its cursor is hidden, handlers for SIGTERM, SIGHUP, SIGQUIT, SIGINT, SIGSEGV, SIGABRT, SIGBUS and SIGFPE restore it and re-raise the signal. They are installed only where the disposition is the default, so a handler of the shell's own wins, and calls `RestoreTerminal()` itself. An `atexit` handler covers normal exits, and on Windows a console control handler does the same.
- **Ctrl-Z** stops pash through `Suspend()`, with the terminal restored while it is stopped, when there is job control: SIGTSTP not ignored, pash not the session leader, its process group in the foreground. On `fg` the editor redraws. Elsewhere, Windows included, Ctrl-Z is undo.
- **Terminals without escape sequences** (`TERM=dumb`, Windows without virtual terminal input): `SupportsVt()` is false. The line editor reads plain lines from stdin. Prompts read plain lines from the terminal, with echo off for secrets.
- **MSYS2 and Cygwin terminals without ConPTY** connect programs to pipes and hide the Windows console behind them. pash reports that it has no terminal, with a hint to use winpty.

### 8.2 Keys

`KeyDecoder` turns the bytes of an xterm-compatible terminal into `KeyEvent`s:

| Input | Key |
|---|---|
| UTF-8, also split between reads | `Char` with the code point. Invalid bytes become U+FFFD and decoding resumes at the next byte. |
| C0 controls | Ctrl+letter (`^A` is `Char 'a'` with Ctrl), Tab, Enter (CR or LF), Ctrl+Space (NUL), Ctrl+`\ ] ^ _` |
| the terminal's erase character (`stty erase`), and DEL or `^H` | Backspace; the other of the two is Ctrl+Backspace |
| `ESC` before a key or a sequence | that key with Alt (macOS terminals send `ESC ESC [ D` for Option+Left) |
| CSI and SS3 | arrows, Home, End, Insert, Delete, PageUp, PageDown, F1–F12, Shift+Tab, with xterm modifiers (`1;5` is Ctrl, `1;3` and iTerm2's `1;9` are Alt), in the xterm, VT220, rxvt and Linux console forms |
| CSI u, modifyOtherKeys | the key by code point, with modifiers |
| bracketed paste | one `Paste` with the text, line breaks normalised to `\n`, capped at 1 MiB |
| anything else | dropped, never typed |

The decoder wipes the bytes it consumed, because they may be a password.

### 8.3 Output and color

- **Policy:** `--color auto|always|never`, else `color` in .pash.conf. `auto` colors a stream only if it is a terminal, `NO_COLOR` is unset or empty, and `TERM` is not `dumb`. Each stream is decided on its own: `pash ls | grep x` gets plain data and colored errors.
- **Depth:** `COLORTERM=truecolor` or `24bit`, or a `TERM` ending in `-direct`, means RGB; a `TERM` containing `256color` means the 256-color palette; otherwise the 16 standard colors. Colors the stream cannot show are approximated.
- **Styled output:** a stream stores its color depth itself (`std::ios_base::iword`), so `out << Styled{ text, styles::Error }` writes plain text into a pipe, whoever holds the stream.
- **Untrusted text** (entry names, field values, completion candidates, PS1 values) is shown through `EscapeControls`: C0 controls as `^X`, C1 controls as `\u009b`, invalid UTF-8 as `\xff`. Vault data, which may come from an imported file or a git remote, therefore cannot move the cursor, set the window title or write the clipboard (OSC 52). `Table`, `PrintTree`, PS1 expansion, the completion list and the editor's own display do this themselves.
- **Widths** are counted one code point at a time, as wcwidth-based terminals (xterm, VTE, tmux) count them: 0 for marks, format characters and Hangul medial jamo, 2 for East Asian wide and fullwidth characters and emoji. The table is generated from the Unicode 15.1 character database by `pash/console/tools/gen_width_table.py`. The cursor moves over whole clusters: a base character with its marks, joined emoji, flags.

### 8.4 Prompts in the style of PS1

`ExpandPrompt(ps1, values, color)` expands bash's escapes. §4.7's `<profile>:<cwd>$ ` is `\u:\w$ `, with the profile in green and the group in blue.

| Escape | Expands to |
|---|---|
| `\u` `\h` `\H` | the profile, the host up to its first dot, the whole host |
| `\w` `\W` | the current group, and its last component (`~` abbreviates a home, if one is set) |
| `\s` | `pash` |
| `\d` `\t` `\T` `\@` `\A` | date and time, always in English |
| `\$` `\n` `\e` `\a` `\\` `\NNN` | `$`, line feed, escape, bell, backslash, an octal byte |
| `\[` `\]` | a part that takes no space on screen, such as a color |

Unknown escapes are kept as they are, as in bash, and an application can define its own. Substituted values are escaped. Without color the SGR sequences are removed, and nothing else.

### 8.5 The line editor and the text area

| Keys | Action |
|---|---|
| ←/→, Ctrl-B/F; Home/End, Ctrl-A/E | move by character; to the start or end of the line |
| Ctrl+←/→, Alt+←/→, Alt-B/F | move by word (letters and digits) |
| Backspace, Delete, Ctrl-D | delete a character; Ctrl-D on an empty line ends input (Eof) |
| Ctrl-W; Alt-Backspace, Ctrl+Backspace; Alt-D, Ctrl+Delete | delete back to whitespace; a word back; a word forward |
| Ctrl-K, Ctrl-U; Ctrl-Y | kill to the end or the start of the line; yank. Consecutive kills collect, as in Emacs. |
| Ctrl-T, Ctrl-_ | transpose characters; undo (a run of typing undoes at once) |
| ↑/↓, Ctrl-P/N | history |
| Ctrl-R | reverse incremental search: Ctrl-R again for older matches, Enter runs the match, Esc keeps it for editing, Ctrl-G restores the line |
| Tab | complete the common prefix; a second Tab lists the candidates in columns, asking first above 100 |
| Ctrl-C, Ctrl-L, Ctrl-Z | interrupt (`^C`); clear the screen; suspend (§8.1) |
| paste | inserted as text; line breaks become spaces |

`ReadText()` is the multi-line text area, for notes and other values of several lines. In it:
- Enter breaks the line, Tab inserts spaces, and a paste keeps its lines.
- ↑/↓ and PageUp/PageDown move by screen rows and keep the column they started in. Ctrl+Home and Ctrl+End go to the ends of the text.
- Ctrl-K at the end of a line joins the next one.
- Ctrl-D, Esc then Enter, or Alt+Enter finish; Ctrl-C cancels.
- Lines after the first are aligned with the prompt, and a hint line shows the finish keys while editing.

The editor never keeps a sensitive value it edits: the sink overloads of `ReadLine` and `ReadText` put the result into a `SecretSink`, record no history, and mask the value on screen when the read ends.

**Prompts for a form.** Every prompt in `Prompts.h` takes `PromptOptions` (`SecretOptions` for the hidden ones):
- a **timeout**: no key for that long throws `TimeoutError`, so a form can follow auto-lock;
- **transient**: the prompt erases itself when it ends instead of staying in the scrollback, so it can ask where a form was (`ReadOptions::transient` for the line editor). Its prompt is one line.

**`ListView`** is the inline list `Choose` is made of, and forms such as `edit`'s (§5.7):
- rows, of which one is selected and shown with `❯`, between a header and a footer that always stay in view; a list taller than the window shows the part around the selection;
- a row may have several lines, and may be one the selection skips, such as a blank line;
- it moves the selection itself (↑/↓, `k`/`j`, Ctrl-P/N, Home/End, PgUp/PgDn; wrapping around) and follows resizes, and returns every other key to its caller, Alt or Shift with the arrows too;
- `NextKey(timeout)` returns nothing when the timeout passes; `Suspend()` erases the view so a transient prompt can ask in its place, and the next `NextKey()` draws it again; `Close(line)` leaves one line instead;
- it draws with the editor's renderer, and needs a terminal with escape sequences.

**Drawing.** What the editor draws is a frame: the prompt's last line followed by the text. The lines of the prompt before its last are written once, above the frame.
- **Wrapping:** rows wrap by themselves. No line break is inserted, so copying from the scrollback gives whole lines, and terminals that re-wrap on resize keep them intact.
- **Wide characters:** one that does not fit at the end of a row moves to the next, and the row is padded so every terminal wraps it the same way.
- **Exactly full rows:** after a row that is exactly full, the cursor gets a row of its own.
- **Redrawing:** each redraw moves up to the frame's first row, clears to the end of the screen and writes the frame in one go. It places the cursor with CR, CUU and CHA, never relative to the last column, whose pending-wrap state differs between terminals.
- **Tall frames:** a frame taller than the window shows the rows around the cursor. When the read ends, the whole text is drawn, so the scrollback holds all of it.
- **Earlier output:** before the first frame, zsh's PROMPT_SP trick keeps a partial line of earlier output from being overwritten.
- **Resizing:** after a resize, the editor assumes the terminal re-wrapped the frame, as VTE, iTerm2, Windows Terminal, kitty and tmux do. xterm truncates instead, which can leave stray rows above the prompt.

### 8.6 Secrets

- **The caller owns secrets.** Hidden input goes into a `SecretSink`, a buffer the caller owns that wipes what it drops. The console never holds a secret itself. The shell passes an `algo::SecureString` through the header-only `SecretSinkFor`, so the password lands in locked, wiped memory without the console depending on algo:
  ```cpp
  algo::SecureString password;
  console::SecretSinkFor sink(password);
  console::ReadSecret(ctx.GetConsole(), "Master password: ", sink);
  ```
- **Hidden prompts** show a `*` for each character typed, so the user sees the keys arrive; the mask can be another character, or none at all, which hides even the length (`SecretOptions`). In them:
  - Backspace, and Ctrl+Backspace too, removes one character, and Ctrl-U removes everything.
  - There is no history, undo or completion.
  - A paste must be one line.
  - Ctrl-C clears the sink and throws `InterruptedError`.
- **`ReadSecretConfirmed`** asks twice and compares in constant time. It holds the second entry in a scratch sink, which it clears. It gives up after three mismatches.
- **`Mask`** shows a sensitive value as `******`, whatever its length.
- **`Reveal`** shows a secret in the terminal's alternate screen, the one full-screen programs use, until a key or a timeout. Leaving it restores the screen, so the secret never reaches the scrollback.
- **Wiping:** the console wipes its own transient buffers when it releases them: decoded input, paste text, the edit buffer and its undo snapshots (a wiping allocator), and frames that showed a secret. Copies made by the C++ library can escape this, as with core's values (§5.8).

### 8.7 Progress

- **`Spinner`** is for work of unknown length, such as deriving a key. It animates on a thread of its own and writes through `Println()` above itself. It ends with `Succeed`, `Fail` or `Stop`.
- **`ProgressBar`** draws `label [██████▌         ]  42%`. It fits the window, drops the label on narrow terminals, and redraws only when what it shows changes.
- **Both** are drawn only when stderr is a terminal. Otherwise their results are plain lines on `Err()`, so logs still show them.
- **Cursor:** they hide the cursor while they run, and the restore path of §8.1 shows it again if the process is killed.
- **Prompts and widgets:** prompts hide an active widget while they ask, and one widget runs at a time.

### 8.8 Tests and the demo

- **Fake terminal:** the tests drive the editor, the prompts and the widgets through `tests/console/FakeTerminal.h`. It replays scripted bytes through the real `KeyDecoder`, as well as key events, timeouts and resizes.
- **Screen emulator:** what is written goes into `tests/console/Screen.h`, a small xterm emulator. Tests check the visible rows and the cursor cell rather than the bytes.
- **Internals:** the edit buffer and the renderer are compiled into the unit tests directly, like the shell's `ArgParser`.
- **Demo:** `pash-console-demo` (`tests/demo/`) is an interactive REPL with every feature and a key tester (`keys`) for checking what a terminal sends. It is built with the tests and never installed.

---

## 9. Plugin system

### 9.1 Binary-boundary rules

Plugins and the host exchange C++ objects (`std::string`, `std::vector`, `sdk::ArgSpec`, `sdk::Arguments`, virtual calls, exceptions). **This is a C++ ABI.** It works because everything is built with the same toolchain and configuration, normally in-tree. The rules that make it reliable:

- **Same compiler, standard library and build type.**
  - On MSVC: `/MD` everywhere (`CMAKE_MSVC_RUNTIME_LIBRARY`). A Debug plugin must never load into a Release host. The ABI tag in §9.3 detects this.
- **Hidden visibility by default.**
  - Set `CXX_VISIBILITY_PRESET hidden` and `VISIBILITY_INLINES_HIDDEN ON`.
  - Mark exports with macros from `generate_export_header`: `PASH_CORE_API`, `PASH_CONSOLE_API`, `PASH_SDK_API`.
  - Linux then behaves like Windows, so a missing export fails at link time on every platform instead of only on Windows.
- **Polymorphic or thrown types that cross the boundary:**
  - They are exported and have an out-of-line key function (the virtual destructor, defined in a `.cpp`).
  - That gives exactly one vtable and one typeinfo per process, so `catch (const core::NotFound&)` works across libraries on libstdc++, libc++ and MSVC.
- **Headers hold no state.** No function-local statics in inline functions and no mutable `inline` variables. Otherwise every library gets its own "singleton".
- **Never set `BUILD_SHARED_LIBS` globally.** It would turn vendored static libraries into shared ones.

### 9.2 Entry point

Every plugin exports the same un-namespaced class name, `PashPlugin`. cloader opens each library with `RTLD_LOCAL` and looks symbols up per handle, so identical names in different plugins never clash. The un-namespaced name also avoids cloader's namespace-macro bug (§14).

```cpp
// pash/sdk/Plugin.h (sketch)
#ifdef PASH_PLATFORM_WINDOWS
#define PASH_PLUGIN_EXPORT __declspec(dllexport)
#else
#define PASH_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#define PASH_EXPORT_PLUGIN(PluginClass)                                                     \
    extern "C" PASH_PLUGIN_EXPORT cloader::Loadable*                                        \
    Cloader_NewLoadableInstance_PashPlugin(void* args)                                      \
    {                                                                                       \
        auto* handshake = static_cast<PashHandshake*>(args);                                \
        if (!pash::sdk::detail::Accept(handshake))                                          \
            return nullptr;                                                                 \
        auto* plugin = new PluginClass();                                                   \
        handshake->outPlugin = plugin;                                                      \
        return plugin;                                                                      \
    }                                                                                       \
    extern "C" PASH_PLUGIN_EXPORT void                                                      \
    Cloader_DeleteLoadableInstance_PashPlugin(cloader::Loadable* instance)                  \
    {                                                                                       \
        delete instance;                                                                    \
    }
```

The macro adds its **own export attribute**. cloader's `DECLARE_CLOADER_NEW_INSTANCE` has `CLOADER_EXPORT`, which is the same.

### 9.3 Handshake and versioning

The host passes a C-layout struct through cloader's `void* args`. It is checked **inside the plugin** (`Accept` is inline) before any C++ object is exchanged:

```cpp
extern "C" struct PashHandshake {
    std::uint32_t magic;            // 'PASH'
    std::uint32_t size;             // sizeof(PashHandshake) as compiled into the host
    std::uint32_t apiMajor, apiMinor;
    const char*   abiTag;           // host's PASH_ABI_TAG
    // written by the plugin:
    std::uint32_t outApiMajor, outApiMinor;
    const char*   outAbiTag;
    const char*   outError;         // static string inside the plugin; copy before unloading
    pash::sdk::Plugin* outPlugin;   // typed pointer; see §9.4
};
```

`Accept()` rejects the plugin, returning `nullptr` with `outError` set, unless all of these hold:

- the magic matches and the size is large enough;
- the API major versions are equal;
- the plugin's minor version is no newer than the host's;
- `strcmp(abiTag, PASH_ABI_TAG) == 0`.

`PASH_ABI_TAG` is a string built by the preprocessor, so it records how each binary was *actually* compiled. It is made from:

- the compiler id and major version;
- `_GLIBCXX_USE_CXX11_ABI` or `_LIBCPP_ABI_VERSION`;
- `_ITERATOR_DEBUG_LEVEL` (MSVC);
- the API major version.

On rejection cloader throws `InstantiationException`. The host reports both sides, for example "cat: built for SDK 2.0 (gcc-15/cxx11), host has SDK 1.3". **No virtual function is ever called on a mismatched object.**

`PASH_SDK_API_MAJOR` and `PASH_SDK_API_MINOR` live in the generated `pash/sdk/Version.h` (§13). Bump the minor version for additive changes. Bump the major version for any change to the layout or vtable of an SDK type.
- **Before 1.0:** the API version is the project version, 0.1, and every plugin is built in-tree with the host. Layout changes made before the first release, such as `console::Console` becoming a pointer to an implementation, do not bump it.
- **Layout stability:** the stateful console classes plugins use (`Console`, `LineEditor`, `Spinner`, `ProgressBar`) keep their state behind such a pointer, so they can grow later without a layout change.

### 9.4 No cross-library `dynamic_cast`

`ClassLoader<T>::NewInstance` does `dynamic_cast<T*>(Loadable*)`. `cloader::Loadable` is header-only and has no key function, so every image has its own weak copy of its typeinfo.

| Runtime | How typeinfo is compared | Result for this cast |
|---|---|---|
| libstdc++ | falls back to comparing names | works |
| MSVC | compares decorated names | works |
| libc++ (macOS, and clang + libc++ on Linux) | compares addresses | can fail spuriously |

So the host instantiates `ClassLoader<cloader::Loadable>` (casting to the same type is a no-op). It takes the typed `sdk::Plugin*` from `handshake.outPlugin`, which the plugin filled in from its own `new`. RTTI is then needed only for exceptions, and the key-function rule covers those.

### 9.5 Loading sequence and lifetime

```mermaid
sequenceDiagram
    participant PM as PluginManager (shell)
    participant CL as cloader ClassLoader of Loadable
    participant P as cat.so
    PM->>PM: discover, trust-check, canonical absolute path
    PM->>CL: ClassLoader(path, "PashPlugin") → dlopen(RTLD_LAZY | RTLD_LOCAL)
    PM->>CL: NewInstance(&handshake)
    CL->>P: Cloader_NewLoadableInstance_PashPlugin(&handshake)
    P->>P: Accept(handshake)
    alt compatible
        P-->>PM: CatPlugin* (and handshake.outPlugin)
        PM->>P: Info(), Register(registrar)
    else rejected
        P-->>CL: nullptr
        CL-->>PM: InstantiationException
        PM->>PM: copy out* strings, report, then destroy loader (after the catch)
    end
```

```cpp
struct LoadedPlugin {                                             // destroyed bottom-up
    std::unique_ptr<cloader::ClassLoader<cloader::Loadable>> loader;   // dlclose happens LAST
    cloader::LoadablePtr<cloader::Loadable> instance;              // deleted via the plugin's own delete fn
    sdk::Plugin* plugin = nullptr;                                 // borrowed (== instance.get())
    std::vector<const sdk::Command*> commands;                     // borrowed; owned by the plugin
};
```

**Lifetime rules:**

- **Plugins are loaded once at startup and never unloaded while pash runs.** Loading about 20 small libraries is cheap.
- **Everything created by plugin code dies before its library is unloaded.** That covers commands and completion candidates. Argument specs are plain data held by the registry, which is cleared before any plugin is unloaded, and parsed `Arguments` live for a single dispatch, so this holds naturally.
- **Shutdown is explicit.** `main()` calls `Shell::Shutdown()` instead of relying on static destructors, in this order:
  1. wipe the session;
  2. clear the registry, completion caches and `$N`;
  3. call `Plugin::Shutdown()` on each plugin;
  4. reset the instances;
  5. reset the loaders in reverse load order.

  This also matters because cloader's `UnloadLibrary` reads a static map that may already be destroyed during static destruction.
- **Keep the loader alive through the `catch`.** `InstantiationException` can hold an `exception_ptr` to an object thrown by plugin code. The loader must outlive that exception object, so it must not be a local inside the `try` block.
- **No non-trivial globals or static registrars in plugins.** Static initializers run during `dlopen`, before the handshake can reject the plugin.

### 9.6 Error handling at the boundary

The host wraps **every** call into plugin code: `Register`, `Info`, `Define`, `Required`, `Run`, `Complete`. Parsing and help rendering run no plugin code.

| Caught | Reported as | Exit |
|---|---|---|
| a usage error from the shell's parser | usage message (or the help text for `--help`) | 2 (0 for help) |
| an invalid argument spec, at registration | warning; only that command is not registered | — |
| `sdk::Error` | its message and hint | its code |
| `core::Error` | its message | mapped (§6.1) |
| `sdk::AccessDenied` | "internal error: plugin 'x' declared access Read but requested Write" | 1 |
| `std::exception`, `...` | "internal error in plugin 'x': …" | 1 |

Messages are copied into host-owned strings **inside** the `catch`, and no `exception_ptr` from plugin code is kept after it. If `Register` throws, only that plugin is disabled. Completion callbacks are `noexcept` where they meet the line editor.

### 9.7 Discovery and trust

A plugin can read the decrypted vault, so loading one is equivalent to trusting it completely.

**Search order** (all paths canonical and absolute; never a bare name, which would trigger the system library search):

1. **The bundled directory.** It is baked in relative to the executable (`PASH_REL_PLUGIN_DIR`; §11.2). The executable's location comes from `/proc/self/exe`, `_NSGetExecutablePath` or `GetModuleFileNameW`, never from `argv[0]` or the current directory.
2. **`--plugin-dir` / `PASH_PLUGIN_PATH`**, with a notice on stderr.
3. **`<PASH_HOME>/plugins/`**, only if `allow-user-plugins = true` in `.pash.conf`.

**Never loaded from:**

- the current directory;
- anything under `<PASH_HOME>/vault/`. Profile directories are git-synced, so a compromised remote could push a library into them.

**POSIX trust check** (in the spirit of ssh's `StrictModes`):

- The file and every directory up to the plugin root must be owned by root or the current user.
- None of them may be world-writable. Group write is accepted only when the group is the user's own primary group: that is what a `002` umask produces on systems with user-private groups (the Ubuntu default), and rejecting it would reject every freshly built plugin there.
- The file must be a regular file, and symlinks must not lead outside the root.

On Windows the hardened DLL search order (§5.8) applies.

**Selection:**

- Every file with the platform's module suffix is loaded, in sorted order. Files are de-duplicated by identity (device and inode, or the Windows file id).
- Built-in names can't be shadowed.
- Otherwise the priority is bundled, then explicit, then user plugins. The first loaded wins and the duplicate gets a warning.
- `disabled-plugins = git, echo` in `.pash.conf` skips listed plugins.
- `--no-plugins` loads none.
- **A load failure is a warning, never fatal.** `pash plugins` lists every candidate with its status (loaded, rejected, failed or untrusted) and the reason. cloader turns every `dlopen` failure into `FileNotFoundException`, so the manager checks file existence and permissions first, and `-vv` turns on `CLOADER_LOG` to show `dlerror()`.

### 9.8 SDK API

The headers in `pash/sdk/include/pash/sdk/` are the reference; this is their outline.

```cpp
namespace pash::sdk {

enum class Access : std::uint8_t { None, Profile, Read, Write };

namespace CommandFlag {
enum : std::uint32_t {
    None          = 0,
    Interactive   = 1u << 0,
    ReplOnly      = 1u << 1,
    Destructive   = 1u << 2,
    Reauth        = 1u << 3,
    ModifiesFiles = 1u << 4,
    EntryScoped   = 1u << 5,
    Hidden        = 1u << 6,
};
}

enum class ExitCode : int { Ok = 0, Error = 1, Usage = 2, AuthFailed = 3, NeedsInteraction = 4, Busy = 5, Interrupted = 130 };

namespace category {                             // the usual headings of `help`, in this order
inline constexpr std::string_view Navigation = "Navigation", Entries = "Entries", Secrets = "Secrets",
                                  Profiles = "Profiles", Shell = "Shell";
}

struct CommandInfo {
    std::string name;                     // "ls"
    std::string summary;                  // one line for `help`
    std::string category;                 // a heading above, or any other text
    std::vector<std::string> aliases;     // {"l"}
    Access access = Access::None;         // minimum
    std::uint32_t flags = CommandFlag::None;
};

struct PluginInfo { std::string name, version, description; };

class PASH_SDK_API ArgSpec;                   // declared arguments and settings: data, §9.9
class PASH_SDK_API Arguments;                 // parsed and checked values, looked up by name, §9.9

class PASH_SDK_API Command {                  // stateless: serves every dispatch, help render and completion
public:
    virtual ~Command();
    virtual const CommandInfo& Info() const = 0;
    virtual void Define(ArgSpec& spec) const;                        // once, at registration; default: no arguments
    virtual Access Required(const Arguments& args) const;            // after parsing; default: Access::None
    virtual std::uint32_t Flags(const Arguments& args) const;        // after parsing, or'ed with Info().flags
    virtual ExitCode Run(Context& ctx, const Arguments& args) const = 0;
    // Complete(...): roadmap, for values no ValueKind describes
};

class PASH_SDK_API Registrar {
public:
    virtual ~Registrar();
    virtual void Add(const Command& command) = 0;    // non-owning; the plugin owns its commands
};

class PASH_SDK_API Plugin : public cloader::Loadable {
public:
    ~Plugin() override;                              // key function in pash-sdk
    virtual PluginInfo Info() const = 0;
    virtual void Register(Registrar& registrar) = 0;
    virtual void Shutdown() noexcept {}
};

struct ProfileInfo {
    std::string name;
    std::filesystem::path directory;                 // <PASH_HOME>/vault/<name>
    std::filesystem::path vaultFile;                 // .../pash.db (encrypted)
};

inline constexpr std::size_t kResultCount = 10;      // $0 to $9

class PASH_SDK_API Session {
public:
    virtual ~Session();
    virtual bool IsInteractive() const = 0;          // REPL or nested shell
    virtual const core::VaultPath& Cwd() const = 0;
    virtual const core::VaultPath& PreviousCwd() const = 0;                 // for `cd -`
    virtual void SetCwd(const core::VaultPath& path) = 0;
    virtual core::VaultPath Resolve(std::string_view userPath) const = 0;   // relative to cwd
    virtual std::optional<core::VaultPath> Scope() const = 0;              // set in a nested shell
    virtual void SetPathResults(std::vector<core::VaultPath> results) = 0;      // $0.. (ls, find)
    virtual void SetValueResults(std::span<const std::string_view> values) = 0;  // $0.. (generate), wiped
    virtual void RequestLock() = 0;                  // lock once this command ends: it gave up waiting for keys
    virtual void SetValueResult(std::size_t index, std::optional<std::string_view> value) = 0;  // cat, nullopt clears
};

struct ClipboardResult { bool autoClear; std::chrono::seconds clearAfter; };

class PASH_SDK_API Clipboard {
public:
    virtual ~Clipboard();
    virtual ClipboardResult Copy(std::string_view text) = 0;   // cleared later, if it still holds this text
    virtual void Clear() = 0;
};

struct NestedShellSpec { std::string prompt; core::VaultPath scope; std::uint32_t filter = CommandFlag::EntryScoped; };

enum class ProcessStream : std::uint8_t { Null, Inherit, Capture };   // Capture: stdout only
struct ProcessSpec {
    std::vector<std::string> argv;            // never a shell; an absolute path, or a name looked up in PATH
    std::vector<std::pair<std::string, std::string>> environment;      // added or replaced
    std::vector<std::string> unsetEnvironment;                         // removed first
    ProcessStream stdoutMode = ProcessStream::Null, stderrMode = ProcessStream::Inherit;
    std::size_t maxOutput = 1 << 20;
};   // no working directory: pass the directory as an argument (git -C DIR); posix_spawn's chdir is not portable
struct ProcessResult { int exitCode; bool interrupted; bool outputTruncated; std::string output; };

class PASH_SDK_API ProfileDraft {             // a profile being put together, hidden until published
public:
    virtual ~ProfileDraft();                  // unpublished: removed, with everything in it
    virtual const std::string& Name() const = 0;
    virtual const std::filesystem::path& Directory() const = 0;   // empty and private at first
    virtual ProfileInfo Publish() = 0;        // checks the vault, then renames the directory into place
};

class PASH_SDK_API Services {
public:
    virtual ~Services();
    virtual Clipboard& GetClipboard() = 0;
    virtual ExitCode RunNested(const NestedShellSpec& spec) = 0;    // §5.7
    virtual bool ReadInputLine(console::SecretSink& out) = 0;        // the next line of stdin (--stdin); not a TTY
    virtual void ReadInput(console::SecretSink& out, std::size_t limit) = 0;   // the rest of stdin, lines joined
    virtual std::unique_ptr<ProfileDraft> DraftProfile(std::string_view name) = 0;   // `git clone`; needs no profile
    virtual std::string DeviceName() = 0;     // the host name up to its first dot, as the prompt's \h
    virtual std::optional<std::filesystem::path> FindProgram(std::string_view name) = 0;
    virtual ProcessResult RunProcess(const ProcessSpec& spec) = 0;   // in the foreground: Ctrl-C reaches it, not pash;
                                                                     // stdin is the null device
};

struct VaultCopy { core::Vault vault; core::VaultHeader header; bool currentPassword; };

class PASH_SDK_API Context {                  // implemented by the shell; one per dispatch
public:
    virtual ~Context();
    virtual Access Granted() const = 0;
    virtual console::Console& GetConsole() = 0;
    virtual Session& GetSession() = 0;
    virtual Services& GetServices() = 0;
    virtual const ProfileInfo& GetProfile() = 0;   // needs Profile, else throws AccessDenied
    virtual const core::Vault& GetVault() = 0;     // needs Read
    virtual core::Vault& EditVault() = 0;          // needs Write (inside the host's transaction)
    virtual bool Confirm(std::string_view question) = 0;   // --yes, or the terminal, or NeedsInteraction
    virtual std::optional<std::string> Setting(std::string_view key) const = 0;   // "cat.results", as written (§11.1)
    virtual std::optional<std::chrono::milliseconds> IdleTimeout() const = 0;    // auto-lock, for forms
    // Needs Read. Another copy of the vault, such as a version in git: the vault's key, or one this command opened
    // a copy with, or the password it was saved with, asked for while the lock is held ("... of 'alice' on origin/main").
    virtual VaultCopy OpenVaultCopy(std::span<const std::byte> file, std::string_view origin) = 0;
    // Needs Write. Run once the host has saved the changes (or found none), still under the lock; dropped if the
    // command or the save fails. EditVault() throws inside it.
    virtual void AfterSave(std::function<void()> action) = 0;
};

// Settings.h: ParseBool(text) and BoolSetting(ctx, key, fallback), which warns about a value that is not one;
// check::Boolean(), check::Integer(min, max), check::OneOf(words): SettingChecks for ArgSpec::Setting().

namespace arg {
core::VaultPath EntryOrScope(Context& ctx, const Arguments& args, std::string_view name);   // §5.7
}

namespace ui {                                // so that every command looks the same (§4.5)
console::Style NodeStyle(const core::Node& node) noexcept;
std::string NodeLabel(const core::Node& node);        // "work/", "github"
std::string PathLabel(const core::Node& node);        // "/work/", "/work/github"
bool ShowsResultNumbers(Context& ctx);                // in the interactive shell, on a terminal
std::string ResultTag(Context& ctx, std::size_t index);   // "$0".."$9", or ""
std::size_t OutputWidth(Context& ctx);
void PrintResults(Context& ctx, std::span<const core::Node* const> nodes, const ResultOptions& options = {});
void PrintValues(Context& ctx, std::span<const std::string_view> values);
void KeepNote(Context& ctx, std::string_view note);    // $9 in the interactive shell
void PrintEntry(Context& ctx, const core::Entry& entry, const EntryView& view = {});   // {show, results}: positions,
}                                                     // $N when results, the note below

// Convenience for commands made of plain functions:
//   SimpleCommand(info, define: void(ArgSpec&), run: ExitCode(Context&, const Arguments&),
//                 required: Access(const Arguments&) = nullptr, flags: std::uint32_t(const Arguments&) = nullptr)
class PASH_SDK_API SimpleCommand;

} // namespace pash::sdk
```

Accessors use a `Get` prefix (as cloader does with `GetMessage()`). A member called `Session()` that returns a `Session&` would change the meaning of the name inside the class, which is ill-formed.

### 9.9 Argument specs and completion

CLI11 is **private to the shell**. A command describes its arguments as plain data, the shell parses, and the command receives the checked values. No parser type crosses the binary boundary, and the SDK and plugins do not compile against CLI11.

- **Declare once.** `Command::Define(sdk::ArgSpec&)` runs once, when the command is registered. The registry keeps the spec, which is host-owned data, and checks it with `ArgSpec::Validate()`. An invalid spec rejects that command with a warning, the same as an invalid name. Parsing, `help` and completion then never call plugin code; only `config` runs a setting's check (below).
- **What a spec declares:**

  | Declaration | Meaning | Read with |
  |---|---|---|
  | `Flag(name, "-r,--recursive", help)` | a switch without a value, counted (`-vv`) | `Flag`, `Count` |
  | `Option(name, "-n,--count", help)` | a switch with one value, or `Values(min, max)` per occurrence; `Repeatable()` accumulates | `Get`, `GetOr`, `Integer`, `All` |
  | `Positional(name, help)` | optional unless `Required()`; `Many()` takes any number | `Get`, `All` |
  | `Rest(name, help)` | everything from the first positional or unknown option on, untouched (`test-run ARGS...`) | `All` |
  | `Subcommand(name, help)` | a nested spec (`profile rename OLD NEW`); `RequireSubcommand()` | `Subcommand()` |
  | `Setting(key, help, default, check)` | a setting of .pash.conf the command reads, `<plugin>.<name>` (§11.1); help lists it under SETTINGS, `config --keys` too, and `config` runs `check` on a new value | `Context::Setting()` |

  The modifiers `Integer(min, max)`, `Choice({...})` and `Default(v)` are checked by the host before `Required()` and `Run()` see the values. `Excludes(other)`, `Placeholder("N")` and `Hidden()` are also available, and `HideChoices()` keeps a long `Choice()` list out of help while it is still checked and completed. `Kind(sdk::ValueKind::Entry)` (`Group`, `Entry`, `Path`, `Field`, `Profile`, `File`, `Command`, `Setting`) tags a value for completion, and it doubles as the placeholder shown in help.
- **The validation rules:**
  - names (`[a-z0-9][a-z0-9-]*`) and switches are unique along every subcommand path, and `-h` and `--help` are reserved;
  - at most one positional takes any number of values, and no optional positional follows it;
  - the rest stands alone, without positionals or subcommands;
  - a spec with subcommands has no positionals;
  - defaults are valid for their type and are never combined with `Required()`;
  - exclusions name arguments of the same spec;
  - settings are declared once, on the command's own spec, and start with its plugin's name, which the registry checks.
- **Positionals are assigned left to right.** Each one takes as many values as it may while leaving enough for the required positionals after it. So `mv a b c` gives `SOURCE...` the values `a b` and `GROUP` the value `c`. A required positional after an optional one would take its place, which is why `edit [ENTRY] [FIELD] [VALUE]` declares all three optional and checks the combinations itself. Options may appear before, between or after positionals, and `--` ends the options.
- **Receiving.** `sdk::Arguments` looks values up by the declared names:
  - `Has` counts only values given on the command line, while `Get` and `Integer` fall back to the default;
  - a name the spec does not declare, or a mismatched accessor (for example `Flag()` on an option), throws `std::logic_error`, which is reported as an internal error of the plugin;
  - names under a subcommand that was not chosen are simply absent.

  Plugin unit tests build an `Arguments` by hand from the spec (`AddValue`, `AddOccurrence`).
- **Inside the shell**, `ArgParser` translates a spec into a fresh `CLI::App` for every parse, with host-owned storage, and copies the results into `sdk::Arguments`. Details:
  - `allow_windows_style_options(false)`;
  - on Windows, `ensure_utf8(argv)` runs before the root parse;
  - REPL lines are tokenized by the shell (shell-like quotes and backslash escapes, `$N` expansion) before parsing;
  - CLI11's `parse(std::vector<std::string>&)` consumes arguments in **reverse** order, so the shell passes a reversed copy;
  - positionals are collected through one catch-all and assigned as described above, because CLI11 either fills them greedily or, with `positionals_at_end()`, treats everything after the first positional as positional.
- **Inside a nested scope** an optional leading `Entry` positional is left to the scope, in the parser and in completion alike (§5.7).
- **How completion works** (`Completer`, in the shell):

  | Token being completed | Candidates |
  |---|---|
  | the first token | commands allowed in the current mode (or nested scope) |
  | a token starting with `-` | the switches of the cached spec (and of the chosen subcommand), and `--help` |
  | a token starting with `$` | the shell variables, as `$NAME` |
  | a value | its choices, then by its `ValueKind`; `Command::Complete()` for the rest is roadmap |

  The words before the cursor are read the way the dispatcher will, `$N` and `$NAME` included, so `cat $1 <Tab>` completes that entry's fields. Vault paths are completed only while the vault is unlocked, and a password result is never expanded. **Completion never prompts**, takes no lock and runs no plugin code.
- **Shell completion scripts** (`pash completion setup|unset [bash|zsh|pwsh] [--profile FILE]`) complete command and option names only. They never unlock the vault.

### 9.10 Writing a plugin

A simplified `plugins/ls/plugin.cpp`; the real one also has `-l`.

```cpp
// plugins/ls/plugin.cpp
#include <pash/sdk/sdk.h>

namespace {

using namespace pash;

class LsCommand final : public sdk::Command {
public:
    const sdk::CommandInfo& Info() const override { return _info; }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("path", "Group to list (default: the current one)").Kind(sdk::ValueKind::Path);
        spec.Flag("one", "-1", "One name per line, even on a terminal");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        sdk::Session& session = ctx.GetSession();
        const auto given = args.Get("path");
        const core::Group& group = ctx.GetVault().GetGroup(given ? session.Resolve(*given) : session.Cwd());

        std::vector<const core::Node*> nodes;
        for (const core::Node& child : group.Children()) {
            nodes.push_back(&child);
        }
        // Columns and $N on a terminal, plain lines for a pipe; the first ten become $0 to $9.
        sdk::ui::PrintResults(ctx, nodes, { .onePerLine = args.Flag("one"), .fullPaths = false });
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "ls",
        .summary = "List the contents of a group",
        .category = std::string(sdk::category::Navigation),
        .aliases = { "l" },
        .access = sdk::Access::Read,
    };
};

class LsPlugin final : public sdk::Plugin {
public:
    sdk::PluginInfo Info() const override { return { "ls", PASH_VERSION, "List the contents of a group" }; }
    void Register(sdk::Registrar& registrar) override { registrar.Add(_command); }

private:
    LsCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(LsPlugin)
```

```cmake
# plugins/ls/CMakeLists.txt
file(GLOB ls_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
pash_add_plugin(ls SOURCES ${ls_sources})
```

---

## 10. Shell internals

The executable (`pash/shell`) owns everything stateful. Its source files:

| Module | Responsibility |
|---|---|
| `main.cpp` | `Shell shell; int code = shell.Run(argc, argv); shell.Shutdown(); return code;` with a last-resort `catch`. |
| `Shell` | Process hardening (§5.8). Runs the clipboard helper when started as `pash --internal-clear-clipboard`, before anything else. Parses global options with the root `CLI::App` (`prefix_command()`), builds the services, loads plugins, then runs either one dispatch (one-shot) or the `Repl`. Reloads the active configuration file after `config` changes it. Tests build it over a fake console with `ShellHooks`: their own bundled plugin directory and clipboard. |
| `Options` | The global options, as parsed. |
| `Paths` | Configuration file and data home resolution (§11.1), vault and user plugin paths, and private directories (0700 all the way down). |
| `Config` | Active configuration file (default `~/.pash.conf`): `key = value` lines, `#` comments. Unknown keys and bad values produce warnings; plugin keys (with a dot) are kept as written. The key table (each key an `sdk::SettingDef` with its check, and where its value goes), value checks and in-place edits (keeping every other byte) for the `config` built-in. |
| `ProfileStore` | Lists, creates, deletes and renames profiles under `vault/`, one `core::VaultStore` per profile directory (§6.5): `profile create` is mkdir (0700), exclusive lock and `Create`; `info` is `Inspect`; `passwd` is `ChangePassword`; `delete` is `Destroy`, unlock, then removing the directory. Recognises PassBashPro profile directories (`config` + `data`) and points to `import-legacy` (§6.8). Profile names match `[A-Za-z0-9_-]{1,32}` and are unique case-insensitively, because they are directory names on case-insensitive filesystems. |
| `SessionImpl` | Current profile, `UnlockedVault`, cwd, nested scope, the results `$0`–`$9` (paths, gaps, or values in wiped memory), shell variables, lock handles, and a command's request to lock. Implements `sdk::Session`. |
| `UnlockChain` | `UnlockSource` implementations: cached key, fd/stdin, password command, TTY prompt (§5.4). |
| `CommandRegistry` | Name and alias lookup, built-in precedence, conflict reporting, the "did you mean" index. Calls `Define` once per command and keeps the validated `sdk::ArgSpec`. |
| `ArgParser` | Parses a command line against an `sdk::ArgSpec` with CLI11 and renders help from it, with the command's SETTINGS after it (§9.9). Besides the root parser in `Shell`, the only user of CLI11. |
| `HelpFormatter` | CLI11's help layout without its "Excludes:" notes, for every help text. |
| `Tokenizer` | Splits REPL lines like a POSIX shell and expands `$N` and `$NAME` (§4.7); also splits `password-command`, where nothing expands. |
| `Dispatcher` | The pipeline in §5.3, for a `DispatchMode`: one-shot, REPL or nested. Also builds `ContextImpl`, handles transactions, and locks the session after a command that asked for it. |
| `ContextImpl` | Implements `sdk::Context` with access checks; plugin settings and the idle timeout come from `Config`. |
| `ServicesImpl` | Implements `sdk::Services`: the clipboard, standard input (refused when it is a terminal) and nested shells. |
| `Clipboard` | `ClipboardImpl` over a platform backend, found on first use; the clear request and the `--internal-clear-clipboard` helper (§4.6). |
| `Repl` | Prompt, `LineEditor`, tokenizer, completion, auto-lock, nested shells. |
| `Completer` | Tab completion from the cached specs and the vault in memory (§9.9). |
| `PluginManager` | §9.5 and §9.7. |
| `builtins/` | An internal plugin, registered through `ClassLoader<Loadable>(&Builtins::NewInstance)` so built-ins go through exactly the same path as external plugins (§12.1). |
| `platform/` | Executable path, data directories, process spawning (`posix_spawnp` / `CreateProcessW`, never `system()`, optionally detached), PATH lookup, clipboard backends (Windows API; `pbcopy`; `wl-copy`/`xclip`/`xsel`; OSC 52 fallback), process hardening. |

---

## 11. Filesystem layout

### 11.1 Data home

The shell selects one configuration file before choosing the data home. It checks
`--config FILE`, then a nonempty `PASH_CONFIG`, then `~/.pash.conf` (`%USERPROFILE%\.pash.conf`
on Windows). Relative paths are resolved at launch against the working directory.
The same file supplies plugin settings and all `config` reads, edits and reloads.
A missing file gives built-in defaults. The first edit creates it.
The updater's internal probe skips user configuration.

When the selected `default-home` is missing, pash warns and asks to create it, defaulting to
no. Refusal exits 1. With no terminal, confirmation requires `--yes` or pash exits 4.
The one-shot `config` command skips this check so users can correct the path.

`PASH_HOME` is resolved in order. The first match wins:

1. `--home <dir>`
2. the `PASH_HOME` environment variable
3. `default-home` from the active configuration file
4. the OS default:

| OS | Default |
|---|---|
| Linux | `$XDG_DATA_HOME/pash`, falling back to `~/.local/share/pash` |
| macOS | `~/Library/Application Support/pash` |
| Windows | `%APPDATA%\pash` (`FOLDERID_RoamingAppData`) |

```
<PASH_HOME>/
├── plugins/                  # user plugins; ignored unless allow-user-plugins = true
└── vault/
    ├── alice/                # one directory per profile
    │   ├── pash.db           # encrypted vault (§6.4)
    │   ├── pash.db.bak       # previous version, written on each save
    │   ├── pash.lock         # advisory lock file
    │   ├── .git/             # optional, managed by the `git` plugin; info/attributes: nothing converted
    │   ├── .gitignore        # written by `git init`: git sees only pash.db, archive/ and these two
    │   ├── .gitattributes    # written by `git init`: * -text, pash.db binary
    │   └── archive/          # reserved for the proposed `archive` plugin
    ├── .pash-new-bob-<hex>/  # a `git clone` being put together: no profile until it is published
    └── bob/
```

| Configuration key | Default | Meaning |
|---|---|---|
| `default-home` | (none) | Data directory, absolute or relative to the configuration file's directory. A leading `~/` denotes the user home. |
| `default-profile` | (none) | Profile used when `-u` and `PASH_USER` are absent |
| `color` | `auto` | `auto`, `always`, `never` |
| `auto-lock` | `10` | REPL idle minutes before locking, and how long the `edit` form waits for a key; `0` disables it |
| `clipboard-clear` | `30` | Seconds before `clip` and `generate --copy` clear the clipboard; `0` disables it |
| `password-command` | (none) | Command whose stdout is the master password (§5.4) |
| `unlock-at-start` | `false` | Ask for the master password when the REPL starts, rather than at the first command that needs it (§5.6) |
| `banner` | `true` | Print the banner when the REPL starts (§4.7) |
| `allow-user-plugins` | `false` | Load `<PASH_HOME>/plugins/` |
| `disabled-plugins` | (none) | Comma-separated plugin names to skip |

Booleans also take `yes`/`no`, `on`/`off` and `1`/`0`. A mistake is a warning with the line number, never an error. The `config` built-in shows and changes these keys (`config --keys` describes them), keeping every other line of the file byte for byte. A running REPL applies `color`, `auto-lock` and `clipboard-clear` at once; the other keys take effect at the next start.

**Plugin settings.** A key with a dot belongs to a plugin: `<plugin>.<name> = value`, such as `cat.results = true`.
- pash keeps these lines as they are written, without a warning, and plugins read them with `Context::Setting()`, which reaches only keys with a dot. They apply at once, since a plugin reads its setting when it runs.
- A command declares the settings it reads with `ArgSpec::Setting(key, help, default, check)` (§9.9). Its help lists them under SETTINGS, `config --keys` describes them after pash's own, and `config` lists them with their values and completes their keys.
- `config` runs the declared check on a value before it writes it (`config cat.results maybe`: "cat.results must be true or false"); a key nothing declares takes any value of one line. pash never checks what .pash.conf already holds, since plugins load after it is read: the plugin checks what it reads (`sdk::BoolSetting()` warns and uses the default).
- pash's own keys are described the same way, as one table of `sdk::SettingDef`s with their checks, so `config` handles both alike.

| Plugin setting | Default | Meaning |
|---|---|---|
| `cat.results` | `false` | In the interactive shell, `cat ENTRY` keeps the first nine fields as `$0`–`$8`, including sensitive values. Both `cat ENTRY` and `cat -n ENTRY` keep the note as `$9` for `clip $9` |
| `git.program` | `git` | The git program for the `git` plugin: a name looked up in PATH, or an absolute path |

### 11.2 Install and build layout

**The build tree mirrors the install tree** (`BUILD_WITH_INSTALL_RPATH ON`), so `build/debug/bin/pash` runs without installing.

Unix (FHS layout):

```
<prefix>/
├── bin/pash                              # RPATH $ORIGIN/../lib/pash
└── lib/pash/
    ├── libpash-core.so.1                 # RPATH $ORIGIN
    ├── libpash-console.so.1
    ├── libpash-sdk.so.1
    └── plugins/                          # each plugin: RPATH $ORIGIN/..
        ├── ls.so
        ├── cat.so
        ├── git.so
        └── …
```

- The private `lib/pash/` directory keeps pash's internal libraries off the system library path.
- On macOS the same layout uses `@executable_path`, `@loader_path` and `@rpath` install names, with `.dylib` suffixes (set explicitly for plugins, because CMake's MODULE suffix on macOS is `.so`).

Portable layout on any OS, shown here on Windows:

```
<install-dir>/
├── pash.exe  pash-updater.exe
├── pash-files.txt                       # official release inventory
├── pash-core.dll  pash-console.dll  pash-sdk.dll
└── plugins/
    ├── ls.dll  cat.dll  git.dll  …
```

When a plugin DLL needs `pash-sdk.dll`, Windows reuses the module already loaded by `pash.exe` under that name.

The plugin directory relative to the executable is computed at configure time (`cmake_path(RELATIVE_PATH)`) and compiled in as `PASH_REL_PLUGIN_DIR`: `../lib/pash/plugins` for a typical FHS prefix and `plugins` for portable builds.

---

## 12. Commands and feature parity

### 12.1 Built-ins (internal plugin, `pash/shell/src/builtins/`)

Built-ins and external plugins use `<pash/sdk/sdk.h>` as their only public Pash include. Built-ins also use private shell headers for host operations. For example, profile commands use `ProfileStore` and `UnlockChain` to manage vault storage and locking. The SDK keeps `VaultStore.h` and `FileLock.h` out of its public includes.

| Command | Access, flags | Notes |
|---|---|---|
| `help [CMD]` (h) | None, EntryScoped | §4.3 |
| `issue` | None | Show how to report a bug or suggest a feature safely, with links to both GitHub forms |
| `version` (ver) | None | Also `pash -V`. The version, then the copyright line, then the SDK API, ABI tag and vendor versions |
| `update [--check]` | None | Check GitHub on demand and show release notes. One-shot installation uses the normal confirmation prompt (§13). |
| `plugins` | None | Loaded, rejected, failed, untrusted and disabled plugins, with reasons |
| `config [KEY [VALUE]]`, `config --unset KEY`, `config --keys`, `config --path`, `config --home` | None | Prints the active data home with `--home`. Shows and edits the active configuration file, plugin settings included, and checks a new value as its key declares (§11.1) |
| `profile list` / `create NAME` / `info [NAME]` / `delete NAME` / `rename OLD NEW` / `passwd [--rehash]` / `use NAME` | None; `delete` Destructive, `use` ReplOnly | Most subcommands name a profile other than the current one, so the built-in drives the profile store, the lock and the unlock chain itself, never holding a lock while it asks. `create` asks twice for the new password. `delete` asks for the password again, then destroys the vault. `passwd` replaces `remaster`: the current password, then the new one twice, and a new salt. `use` replaces `checkout`: it switches the REPL to another profile and locks the current one. |
| `passwd [--rehash]` | None, Reauth | `profile passwd` under its usual name. A built-in, because only the host asks for the master password (§5.8). |
| `cd [GROUP\|-]` | Read, ReplOnly | No argument: the root. `-`: the previous group, which it prints. |
| `pwd` | None, ReplOnly | |
| `clip TEXT` (copy, cp), `clip --entry ENTRY [--field FIELD]`, `clip --clear` | None, Read for a field; EntryScoped | The clipboard, cleared after `clipboard-clear` seconds (§4.6) |
| `set [NAME [VALUE]]` / `unset NAME...` | None, ReplOnly | Shell variables (§4.7) |
| `flush` (fl) | None, ReplOnly, EntryScoped | Forgets `$0`–`$9` |
| `exit [CODE]` (quit, q) | None, ReplOnly, EntryScoped | Leaves the REPL, or a nested shell |
| `clear` (cls) | None, ReplOnly, EntryScoped | Clears the scrollback too, which may show secrets |
| `history [-c]` | None, ReplOnly | |
| `lock` / `unlock` | None / Read, ReplOnly | Wipe the key now, or unlock now |
| `pash` | None, Hidden, Interactive | The easter egg of PassBashPro, built in so that it never shows: not in `help`, completion or `plugins`. The logo full screen on the alternate screen, centered, in a rainbow that moves every frame (25 a second) until a key is pressed; colors only where the terminal has them. A window smaller than 100x29 gets a compact logo and a hint to enlarge it; `TERM=dumb` gets the logo as plain lines. |

### 12.2 Plugins (one command each, in `plugins/<cmd>/`)

Implemented:

| Plugin | Access | Flags | Synopsis |
|---|---|---|---|
| `ls` (l) | Read | | `ls [PATH] [-l] [-1]`: columns on a terminal, one per line into a pipe, `-l` adds kind and size; an entry lists itself; results `$0`–`$9` |
| `tree` | Read | | `tree [GROUP] [-L N] [-g]` (`-g`: groups only), with the count of groups and entries shown |
| `find` (f) | Read | | `find [GROUP] PATTERN [-r] [-a]`: names in any case; `-r`: a regular expression; `-a`: also field names, values that are not sensitive, and notes; full paths; results `$0`–`$9` |
| `cat` | Read | EntryScoped | `cat [ENTRY] [FIELD...] [-s\|--show] [-n\|--note]` (replaces `more`): the fields with their positions on a terminal, then the note; or the bare values of the fields named (by name or position), or the bare note. With `cat.results = true`, the first nine fields become `$0`–`$8` and the note becomes `$9` in the interactive shell (§11.1) |
| `edit` (mod) | Write | EntryScoped; Interactive for the form and for a value it asks for | `edit ENTRY FIELD [VALUE]` with `-s`/`-p`, `--stdin`, `-d`, `-r NAME`, `-m N`; `edit ENTRY -n [TEXT]` for the note; `edit ENTRY` alone, the form (§5.7). A missing entry is created. |
| `touch` | Write | | `touch [-p] ENTRY...`: an entry that exists stays as it is; `-p` creates the groups above |
| `mkdir` | Write | | `mkdir [-p] GROUP...` |
| `mv` (move, rename) | Write | | `mv SOURCE... DEST`: into a group that exists, keeping the names; or, for one source, to a new path, which also renames (`Vault::MoveTo`). Never replaces anything. A DEST typed with a trailing `/` must be a group. |
| `rm` (remove) | Write | Destructive unless `-f` | `rm [-r] [-f] PATH...`: a group needs `-r`, even an empty one; `-f` skips the question and paths that do not exist; `rm /` refused |
| `echo` | None | | `echo [-n] [TEXT...]` |
| `generate` (gen) | None; Write with `--set` | EntryScoped | `generate [-l N] [-n N] [--no-upper] [--no-lower] [--no-digits] [--no-symbols] [--no-ambiguous] [-c\|--copy] [--set [ENTRY] FIELD]`, from the OS random source without bias (`algo::GeneratePassword`), with every kind of character asked for; results `$0`–`$9`; `--copy` shows nothing; `--set` stores the password in a field, marked sensitive, and shows nothing |

| `git` | None; Profile; Write for `merge` | ModifiesFiles for what writes; Destructive for `sync --keep-local`/`--take-remote` | `git init [URL]` / `clone URL [PROFILE]` / `remote [URL\|--remove]` / `status` / `log [-n N]` / `commit [-m TEXT]` / `sync [-m TEXT] [--keep-local\|--take-remote]` / `merge`: the vault shared through a git remote (below) |

A command given several paths is all or nothing: if one fails, the transaction rolls back the whole command.

**The `git` plugin** wraps git; only its own subcommands exist, and nothing is passed through.
- **Each subcommand declares what it needs** (`Required()`, `Flags()`): `clone` needs no profile, since it makes one; `status`, `log` and showing the remote read, under the shared lock; `init`, `commit`, `sync` and a change of remote write files, under the exclusive lock; `merge` opens the vault (`Write`). None but `merge` asks for the master password: git only sees the encrypted file.
- **How git runs** (`Services::RunProcess()`, §9.8): `git.program` (§11.1), with `--no-pager`, hooks off, no fsmonitor, symlinks and line endings left alone, `protocol.ext.allow=never`, no submodules and no background gc. The repository is named exactly (`-C`, `GIT_DIR`, `GIT_WORK_TREE`), so a repository around the profile directory is never used, and variables that would point git elsewhere are removed. Standard input is empty: git asks for credentials on the terminal itself, and is told not to (`GIT_TERMINAL_PROMPT=0`) when there is none. Commits are always the profile's on this device, `alice <pash@DEVICE>` (`Services::DeviceName()`), whatever git's configuration or environment says. Default messages never name an entry: "Add the vault", "Update the vault", "Merge origin/main".
- **What git keeps:** `pash.db`, `archive/`, `.gitignore` and `.gitattributes`, staged by name. The ignore file lists only those; the attributes, and `.git/info/attributes`, which a remote cannot override, keep git from filtering or converting them. A URL starting with `-`, with control characters, or with the `ext::` or `fd::` transport is refused, and a local path made absolute.
- **`sync`** commits, fetches, then pushes, or fast-forwards after checking the incoming vault's header and copying the current one to `pash.db.bak`. When both sides changed, it stops: `merge`, or `--keep-local` / `--take-remote`, which make a merge commit of one side's files with both parents.
- **`clone`** puts the clone together in a `ProfileDraft` (§9.8), without checkout until the vault is checked and the attributes are written; a remote whose HEAD names a missing branch gets the only one, or `main`. Published only once it holds a vault and none of a device's own files (`pash.lock`, `pash.db.bak`); otherwise nothing is left.
- **`merge`** opens the remote's vault and the last common one (`Context::OpenVaultCopy()`), and merges them into the open vault, entry by entry (`core::ThreeWayMerge()`): what changed on one side only is taken; an entry changed on both sides keeps both, the remote's beside it as `name (remote)`; a removal loses to a change; a group goes only when nothing of ours is left in it. Merging the same versions again changes nothing. It refuses to undo a master password changed on the remote: the remote's copy must open with the current password, or still have the last common version's salt. The merge commit, with both parents, is made by `Context::AfterSave()` once the merged vault is saved; if that fails, the vault stays saved and running `merge` again makes the commit.

Planned:

| Plugin | Access | Flags | Synopsis |
|---|---|---|---|
| `export` | Read | (plaintext: Reauth, Destructive) | `export FILE` (encrypted copy) / `export --plain FILE` (XML, with warning) |
| `import` | Write | Destructive | `import FILE` (pash.db or pash's plain XML), merged or replacing |
| `import-legacy` | Write | | `import-legacy FILE [--into GROUP]` merges a PassBashPro `order 66` dump (§6.8); a name clash aborts the whole import; reminds the user to delete the plaintext file |
| `archive` (arv) | Profile | ModifiesFiles for writes | `archive [list]` / `add FILE [NAME] [--move]` / `get NAME FILE` / `rm NAME` (attachments in `archive/`, versioned by git) |

The build compiles every plugin unless the list is narrowed: `-DPASH_PLUGINS="ls;cat;git"`.

### 12.3 Mapping from PassBashPro

**Main shell** (the `global` table in `PassBashPro/src/exec/Init.cpp`):

| PassBashPro | pash | Change |
|---|---|---|
| `cd` | `cd` built-in | `cd -` kept. The stale pointer after reload is fixed, because the cwd is a path. |
| `ls`, `l` | `ls` plugin | Adds `-l`, `-1` and the results `$0`–`$9` |
| `touch` | `touch` | Accepts several entries; `-p` for missing groups |
| `mkdir` | `mkdir` | `-p` for missing groups |
| `rm` | `rm` | Any path, not only descendants of the cwd. `-rf` bundling works. Confirms on a TTY, unless `-f`. |
| `move`, `mv` | `mv` (move, rename) | Several sources; one source to a new path also renames |
| `rename`, `rn` | `mv` (rename) | DEST is a path, as for `mv`: `rename /work/github /work/gh` |
| `cat` | `cat` | With fields, prints their bare values |
| `more` | `cat --show` | |
| `save`, `s` | dropped | Autosave after every write (§5.3) |
| `pwd` | `pwd` built-in | |
| `tree` | `tree` | Adds `-L` and `-g` |
| `find`, `f` | `find` | Regex is opt-in with `-r`; `-a` also searches values that are not sensitive. The ignored third positional is now an error. |
| `clear`, `cls` | built-in | |
| `version`, `ver` | built-in | |
| `update` | built-in | Stable releases only |
| `exit`, `quit`, `q` | built-in | |
| `edit`, `mod` | `edit` (mod) | One-shot forms for scripts, and a form on the terminal in place of the edit mode, saved all at once (§5.7). A missing entry is created when it is saved. |
| `help`, `h` | built-in | Generated from the command specs, not from `manual/*.txt` |
| `remaster` | `passwd`, `profile passwd` | Hidden and confirmed input, and atomic |
| `profile`, `branch` | `profile list/create/delete` | No passwords in argv |
| `checkout` | `profile use` (REPL) or `-u` (one-shot) | |
| `import` | planned | See section 12.2 |
| `export` | planned | See section 12.2 |
| `copy`, `cp`, `c` | `clip` (copy, cp) | Copies a field (`clip --entry ENTRY [--field FIELD]`) or text (`clip TEXT`), and clears the clipboard later. `c` is no longer an alias. |
| `echo` | `echo` plugin | Prints its arguments, after `$N` and `$NAME` expansion |
| `flush`, `fl` | `flush` (fl) | Forgets `$0`–`$9`, which may hold passwords from `generate`; `history -c` forgets the history |
| `git` | `git` plugin | No `system()`, and no argv passed through: only pash's own subcommands (`init`, `clone`, `remote`, `status`, `log`, `commit`, `sync`, `merge`). Two devices' changes are merged entry by entry instead of one overwriting the other; no lost edits. `git destroy` is dropped (remove `.git` manually). |
| `tea`, `encrypt` | dropped | Legacy ECB file encryption |
| `generate`, `gen` | `generate` (gen) | The OS random source, without bias, instead of `rand()`; the passwords become `$0`–`$9` as before; `--copy`, and `--set [ENTRY] FIELD` |
| `archive`, `arv` | planned | See section 12.2 |
| `pash` | built-in, hidden | The easter egg: the logo, now full screen and animated (§12.1). The version and the copyright are also in `version` |
| `order` (incl. `66`/`99`) | dropped | Legacy plaintext dump. Core has a reader, but no import or export command ships yet. |

**Editor** (the `editor` table). Edit mode is gone: its commands are `edit`'s one-shot forms, and the form's keys. Fields are addressed by name or by their position from 0, PassBashPro's "id"; the position is their order, which replaces `weight`.

| PassBashPro (`edit` mode) | pash, one-shot | the form |
|---|---|---|
| `see`, `s` | `cat` | what it shows |
| `more` | `cat --show` | `v` on a sensitive field |
| `set KEY\|VALUE[\|WEIGHT]`, `st` | `edit ENTRY KEY VALUE` (a new field goes last) | `a` |
| `setk ID\|KEY`, `sk` | `edit ENTRY ID -r KEY` | `r` |
| `setv ID\|VALUE`, `sv` | `edit ENTRY ID VALUE` | `e`, Enter |
| `setw ID\|WEIGHT`, `sw` | `edit ENTRY ID -m POSITION` | `J`, `K` |
| `unset ID`, `ust` | `edit ENTRY ID -d` | `d` |
| `generate`, `gen` | `generate --set ENTRY FIELD` | `g` |
| `clear`, `cls`, `c`; `help`, `h`; `exit`, `quit`, `q` | the built-ins of the same names | `q` leaves |

Arguments are no longer split on `|`. Normal shell quoting applies. New: a note per entry (`edit ENTRY -n`, `n` in the form), sensitivity marks (`-s`, `-p`; `s`), and nothing is written until the form is saved.

**Hidden table:** `unk` and `edit_unk` are replaced by the dispatcher's "unknown command / did you mean" path. `order` is dropped (see above).

**Service table.** These internal entry points were never user commands:

| PassBashPro service | Replaced by |
|---|---|
| `start` | `Shell::Run` |
| `login` | profile resolution plus the unlock chain (§5.3, §5.4) |
| `host` | `Repl` |
| `editor` | the `edit` form (§5.7) |
| `profile`, `remaster`, `checkout`, `save`, `import`, `export`, `git`, `archive` | the commands above |

**Other behaviour changes:**

| Area | PassBashPro | pash |
|---|---|---|
| Root path | `./` | `/` |
| Command-name case | case-sensitive in the main shell, lowercased in the editor | always case-sensitive |
| Data location | under the working directory | the data home |
| Master password | 6–16 characters | at least 8, any UTF-8, no maximum. Imported data gets the new profile's password. |
| Escape key | ESC aborted input | Ctrl-C (ESC is normal key input for escape sequences) |

---

## 13. Build system

The project declares CMake 3.21. Preset format 6 requires CMake 3.25 or newer.

**Top-level `CMakeLists.txt`:**

- `project(... LANGUAGES C CXX)`, because Monocypher is C.
- `CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`.
- `CMAKE_POSITION_INDEPENDENT_CODE ON`.
- MSVC: `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"`.
- Output directories laid out as in §11.2.
- Options:
  - `PASH_BUILD_TESTS` and `PASH_BUILD_DOCS` (both off unless enabled by a preset or option);
  - `PASH_PLUGINS` (the list of plugins to build; default all);
  - `PASH_LAYOUT` (`fhs` or `portable`; default `fhs` on Unix and `portable` on Windows);
  - `PASH_SANITIZERS` (empty by default; for example `address;undefined`; see below).
- `pash/CMakeLists.txt` adds the SDK before the shell.

**`pash/sdk/CMakeLists.txt`** generates `pash/sdk/Version.h` from `Version.h.in`. It contains `PASH_VERSION_*`, `PASH_SDK_API_MAJOR`, `PASH_SDK_API_MINOR` and `PASH_ABI_TAG` (the tag's preprocessor logic lives in the header), and `PASH_AUTHOR`, `PASH_COPYRIGHT_YEAR` and the line built from them, `PASH_COPYRIGHT`. The author and the year are set once, as `PASH_AUTHOR` and `PASH_COPYRIGHT_YEAR` in the top-level `CMakeLists.txt`.

**Binary metadata.** The installable executables, shared libraries and bundled plugins use
`pash_add_metadata` in `cmake/metadata.cmake`. The root project version, homepage, `PASH_COMPANY`
(Tony's Studio), `PASH_AUTHOR` (Tony Lewis) and `PASH_COPYRIGHT_YEAR` supply the release fields.
Each binary also identifies its component, original filename and build configuration. Debug embeds
only a component-specific debug note in this metadata. The CLI version and plugin handshake remain
available in every configuration.

- Windows uses a `VERSIONINFO` resource with a zero fourth version component and the Debug flag for
  Debug builds. In every configuration, `pash.exe` embeds `assets/favicon.ico` and `pash-updater.exe`
  embeds `assets/favicon-updater.ico`, which adds an update badge to each original frame. Inspect the Details
  tab in Explorer or run `(Get-Item .\pash.exe).VersionInfo | Format-List *` in PowerShell.
- Linux uses the UAPI.8 ELF package note. Run `readelf -n bin/pash` to display the JSON, even after stripping.
- macOS embeds a property list in the Mach-O file. Run `otool -s __TEXT __info_plist bin/pash` to inspect the section.

Run `ctest -R '^metadata-'` in a test build directory to check each binary. For multi-configuration
builds, add `-C Debug` or `-C Release`.

**`cmake/common.cmake` helpers:**

| Helper | What it does |
|---|---|
| `pash_configure_target(target)` | C++20, warnings (`-Wall -Wextra -Wpedantic`; MSVC `/W4 /permissive- /utf-8`), hidden visibility, inlines hidden |
| `pash_add_library(name SHARED\|STATIC SOURCES … PUBLIC_DEPS … PRIVATE_DEPS …)` | Target `pash-<name>`, alias `pash::<name>`; include dir `include/`; `generate_export_header` → `<pash/<name>/Export.h>` with `PASH_<NAME>_API`; install rules; RPATH |
| `pash_add_executable(target SOURCES … DEPS …)` | The `pash` executable: staged, installed, RPATH to the private library directory |
| `pash_add_plugin(cmd SOURCES … [DEPS …] [OUTPUT_DIRECTORY dir] [NO_INSTALL])` | `MODULE` library named `<cmd>` with `PREFIX ""` (and `.dylib` on macOS); links `pash::sdk`; output and install into the plugin directory; RPATH `$ORIGIN/..`. `OUTPUT_DIRECTORY` builds it elsewhere, uninstalled (the test plugins). |

**Sources** are listed with `file(GLOB_RECURSE … CONFIGURE_DEPENDS …)` in each component's `CMakeLists.txt`: `include/*.h`, `src/*.h` and `src/*.cpp`. `CONFIGURE_DEPENDS` re-checks the glob on every build, so adding or removing a file needs no CMake edit. Generated headers (`Version.h`, `BuildConfig.h`) are added explicitly. The unit tests glob their suite directories the same way, and each plugin globs its own directory.

**Platform detection** happens once, in the top-level `CMakeLists.txt`. It sets the CMake variables `PASH_PLATFORM` and `PASH_PLATFORM_<NAME>`, and defines the matching macros, set to 1, for every source in the tree:

| Macro | Platform |
|---|---|
| `PASH_PLATFORM_WINDOWS` | Windows |
| `PASH_PLATFORM_MACOS` | macOS |
| `PASH_PLATFORM_LINUX` | Linux. Other Unix-like systems get a warning and try these code paths. |
| `PASH_PLATFORM_POSIX` | macOS and Linux: the code in `src/posix/` |

Exactly one of the first three is defined. Sources test them with `#ifdef PASH_PLATFORM_...`, and CMake code tests the variables. Compiler macros such as `_WIN32`, `__APPLE__` and `__linux__` are not used. These stay as they are, because they are not platform tests:
- feature tests (`MADV_DONTDUMP`, `F_FULLFSYNC`);
- compiler tests (`MSVC`, `_MSC_VER`);
- Windows SDK settings (`WIN32_LEAN_AND_MEAN`).

`Random.cpp` stops with `#error` if no platform macro is defined.

**Platform code** lives in `src/posix/` and `src/windows/` (`src/platform/` in the shell). CMake never chooses between them: every platform compiles every file, and each one wraps its whole contents in `#ifdef PASH_PLATFORM_POSIX` or `#ifdef PASH_PLATFORM_WINDOWS`. The other platform's file is then an empty translation unit, which is valid C++ and draws no warning. Small differences inside a shared file use the per-OS macros: for example, `Random.cpp` uses `getrandom` on Linux and `arc4random_buf` on macOS. Only link dependencies (`bcrypt` for algo on Windows) stay in CMake, as generator expressions on `PASH_PLATFORM_WINDOWS`.

**`cmake/sanitizers.cmake`** applies `PASH_SANITIZERS` to every target in the tree, vendored ones included, before any target is created, so instrumented and uninstrumented code never meet.
- GCC and Clang accept `address`, `undefined`, `leak` and `thread`. They get `-fsanitize=<list> -fno-sanitize-recover=all -fno-omit-frame-pointer`, so a test that triggers a report fails.
- `thread` cannot be combined with `address` or `leak`. Unknown names are a configure error.
- MSVC gets `/fsanitize=address`, with `/RTC1` removed and incremental linking off; it ignores the other sanitizers with a warning. Run the tests from a Developer prompt, so the ASan runtime DLL is found.
- MemorySanitizer is not offered: it needs an instrumented standard library.
- The `sanitize` preset is `address;undefined` in `build/sanitize`.

**`cmake/layout.cmake`** computes the install directories for `PASH_LAYOUT`, the RPATHs, `PASH_REL_PLUGIN_DIR` and `PASH_PLUGIN_SUFFIX` (§11.2). The shell gets the last two through a generated `BuildConfig.h`. Output directories end in `$<0:>`, so multi-config generators don't add a per-config subdirectory that would break the relative layout.

**`plugins/CMakeLists.txt`** treats every subdirectory with a `CMakeLists.txt` as a plugin and adds the ones selected by `PASH_PLUGINS`. An unknown name is a configure error.

**`vendors/CMakeLists.txt`:**

| Vendor | Integration |
|---|---|
| tinyxml2 (submodule) | `add_subdirectory(… EXCLUDE_FROM_ALL)`, `tinyxml2_BUILD_TESTING OFF`, static, PIC |
| cloader (submodule) | `add_subdirectory(… EXCLUDE_FROM_ALL)`, nothing else. As a subproject cloader defines only its two targets: `cloader::cloader` (static, linked into the executable) and `cloader::headers` (for the SDK and plugins). Its tests, examples and install rules are off by default, and it touches no global settings. |
| CLI11 (submodule) | A local header-only INTERFACE target `CLI11::CLI11` over `CLI11/include`, linked privately by the shell only (§9.9). |
| nlohmann/json (submodule) | Header-only `nlohmann_json::nlohmann_json` over `json/single_include`, private to the shell for release metadata and manifests. |
| PicoSHA2 (submodule) | Header-only `PicoSHA2::PicoSHA2`, private to the shell and standalone updater for SHA-256 verification. |
| Monocypher (submodule) | A local static PIC C target `monocypher::monocypher` wrapping `src/monocypher.c` (upstream ships no CMake). |

**Tests** (`PASH_BUILD_TESTS=ON`, top-level `tests/`, doctest sources shared across build configurations). The unit suites build into one binary, `pash-unit-tests`, and each test file is a CTest test of its own, `unit-<suite>-<file>`, which runs that binary with doctest's `--source-file` filter:

| Suite | Implemented | Planned |
|---|---|---|
| `algo` | RNG fills buffers; secure wipe; `SecureBuffer`, `SecureString` and `Key` (zero-filling, deep clones, moves, growth, self-append, constant-time equality); Argon2id known answers (reference-implementation vectors, multiple lanes, memory rounding, default parameters) and parameter validation; the draft-irtf-cfrg-xchacha XChaCha20-Poly1305 vector; round-trip and in-place sealing; tampered ciphertext, tag, associated data or nonce and a wrong key rejected without writing output; bad buffers and empty keys rejected. Every expected value was also reproduced with OpenSSL (Python `cryptography`); generated passwords (length, every kind of character, policies, no look-alikes, refused policies) | |
| `core` | UTF-8 and naming rules; `VaultPath` parsing and normalisation; every model operation and its errors, sorting, revisions and no-ops, deep copies and moved-from vaults, walks, merges (including clashes that change nothing), the depth limit and reference stability; transactions; the codec's golden output, round-trips of every special character, every rejection with its line, and a mutation smoke loop; the header's golden layout, every header byte tampered, truncation, wrong passwords and KDF limits; `VaultStore` create, open, save and backup, refresh outcomes, conflicting saves, password changes, destroy, stale temporaries and wrong lock tokens; atomic writes failing without harm; lock contention, release, a deleted lock file, and no inheritance by child processes (POSIX); PassBashPro dump mapping, duplicate-key and number-key renames and rejections; positions as selectors, `ReplaceFields`, notes in the model, the codec and transactions; headers read from bytes without a password, copies opened from memory with a key or a password, after a password change and damaged; the three-way merge (every rule, groups, a group against an entry both ways, renames, copy names, merging twice, an empty base) | |
| `console` | `Console` streams, per-stream colors and the lazily opened terminal; UTF-8, cell widths, clusters, escape sequences and `EscapeControls`; SGR, color approximation and `ResolveColor`; the key decoder (every sequence family, split reads, paste, invalid input, the erase character); PS1 escapes; history; the edit buffer (words, kills, yank, transpose, undo, lines); frame layout and redrawing on an xterm emulator (wrapping, wide characters, exactly full rows, PROMPT_SP, tall frames, resizes); the line editor and the text area through a fake terminal (every key binding, history, reverse search, completion, paste, initial text, Ctrl-L, Ctrl-Z, timeouts, sensitive editing, the `std::getline` fallback); hidden and confirmed input into sinks, `Confirm`, `Choose`, `EditText`, transient prompts and timeouts, terminals without escape sequences and no terminal at all; `ListView` (drawing, selection keys, skipped lines, windows of long lists, resizes, timeouts, suspending, closing); `Reveal` in the alternate screen; the spinner and the progress bar | |
| `sdk` | handshake acceptance and every rejection rule; ABI tag contents (no CLI11); `ArgSpec` switch parsing, placeholders and every validation rule; `Arguments` defaults, counts, integers, subcommand paths and misuse; `SimpleCommand` define, run, `Required(args)` and `Flags(args)`; `HideChoices()`; declared settings and their keys; `ParseBool`, `BoolSetting` and the usual checks; `arg::EntryOrScope`; the `ui` labels; errors caught by base type | |
| `shell` | `ArgParser`: bundled, attached and `=` values; `--`; integer ranges, choices and hidden choices; repeatable and multi-value options; positional assignment (`mv`, `set`), and inside a nested scope; options after positionals; exclusions, enforced but not in help; subcommands, an unknown one named, and `--` inside one; the pass-through rest; help text. the SETTINGS section of help. Paths and the data home; `.pash.conf` parsing, warnings, the key table, plugin keys kept as written, checks, and in-place edits; profiles; the tokenizer, quoting, `$N`, `$NAME` and `${...}`; the unlock chain (fd, password command, terminal, retries, explicit sources, copies of a vault and their prompt); the session (profile order, locks, unlock, reauth, reloads, gaps in `$0`–`$9`, value results, variables, lock and reset); process spawning (no shell, removed variables, no search of the current directory, Ctrl-C in the foreground reaching only the child); profile drafts, published or removed, and read-only files removed; the dispatcher (access gating, `AccessDenied`, rollback, save and conflicts, busy locks, Reauth, Destructive and `--yes`, ReplOnly and Interactive, nested filters, re-checking the cwd after a write, a lock asked for by a command, `AfterSave` and `OpenVaultCopy`); reading standard input and running programs for commands; the built-ins, `config` with plugin settings; the REPL through a fake terminal (the banner, creating the first profile, lazy unlock, `unlock-at-start`, `$N`, variables, Tab, auto-lock, live `config`, nested shells, `profile use`, history); completion; the clipboard (the helper's request, the clear decision, backend detection, a program backend through a stand-in `xclip`) | lock contention between two processes |
| `commands` | Each bundled plugin through a real shell in-process (`tests/commands/CommandTest.h`), loaded from the build tree, against a temporary profile and a fake clipboard: `ls` (columns, numbers, `-l`, `-1`, ten results), `tree`, `find` (any case, `-r`, `-a` never matching sensitive values), `cat` (masks, bare values, escapes, nested scope, positions, the note, `--note`, `cat.results`), `edit` (every one-shot form and clash, prompts, `--stdin`, notes, missing entries and groups, no terminal; the form: what it shows, every key, moves, the status line, saving, discarding, Ctrl-C, a new entry, the idle timeout that locks, a terminal that cannot draw it), `touch`, `mkdir`, `mv` (into groups, renames, never replacing, all or nothing), `rm` (confirmation, `-f`, `-r`, the root, the current group), `echo`, `generate` (lengths, kinds, no bias in the alphabet, `--copy`, `--set`, results, `clip $N`, `flush`), `git` against real git, with a bare repository as the remote and two fixtures as two devices, isolated from the machine's git configuration (every subcommand and refusal, pulls the shell reloads, both overrides, clones that fail and leave nothing, merges with conflicts and with a password changed on the remote, a merge commit that failed and is made again, locks, an interrupted git; skipped without git). A plugin left out of `PASH_PLUGINS` takes its tests with it. | |
| `integration` | The real `pash` run through `tests/integration/RunCase.cmake`, asserting exit codes, stdout and stderr: global options, `--color` included; built-ins; bundled-plugin discovery; dispatch, aliases, usage errors, checked integer options, subcommands and `--help` through a plugin; access raised after parsing; a command with an invalid argument spec rejected while its sibling works; options and subcommands `git` does not have refused, and `git clone` needing no profile; programs run for a plugin (not found, a relative path, captured output, an exit code); `core::NotFound` and `sdk::Error` thrown by a plugin and caught *by type*; untyped plugin exceptions; API- and ABI-mismatch rejection; a library without the entry point; a plugin whose `Register` throws, with its half-registered command rolled back; built-ins not shadowable; a world-writable plugin reported as untrusted and never opened (POSIX). Every case gets its own `PASH_HOME` and `PASH_CLIPBOARD=none`. `VaultCase.cmake`: profiles created, used, re-keyed, renamed and deleted, with every access level. `CommandsCase.cmake`: the basic commands end to end against the vault on disk, `edit` with `--stdin` after `--password-stdin`, positions, notes, `generate --set`, and a plugin setting through `config`. `GitCase.cmake`, where git is installed: two data homes sharing a vault through a bare repository: share, clone, change both, merge, sync both, keep one side, and what the remote holds. `config`, `clip` without a clipboard, and the clipboard helper's checks | |

**Continuous integration**

- `pr.yml` runs both reusable workflows for ready pull requests. It compares the PR head with its merge base to identify [documentation-only changes](../CONTRIBUTING.md#send-a-pull-request). New pushes and conversion to draft cancel earlier runs for that PR.
- Protect `main` by requiring a pull request and the `PR checks` status from GitHub Actions. Require branches to be up to date before merging and disallow bypasses. Once the aggregate check is available, replace individual matrix requirements with it so documentation-only PRs can merge. Pushes to `main` do not repeat the test suites.
- `ci.yml` builds, tests and installs the debug and release presets on Linux (GCC and Clang with libc++), macOS and Windows. The installed program must load the Git plugin. Release jobs also test the installer against offline fixtures on Linux GCC, macOS and Windows, including both PowerShell versions.
- `sanitize.yml` runs the sanitizer preset on Linux with both toolchains and on macOS. `docs.yml` builds Doxygen HTML and publishes GitHub Pages.

**Portable installation.** `scripts/install.sh` and `scripts/install.ps1` select one stable asset for the detected platform from `SHA256SUMS`, download the versioned archive and check its digest. They extract beside the destination, check for an executable and inventory, then move the package into a new or empty folder. For confirmed reinstalls, the downloaded helper handles replacement and rollback using the same transaction as self-update. They print PATH instructions without changing the environment. See the [developer guide](DEVELOPMENT.md) for the offline installer tests.

**Release** (`.github/workflows/release.yml`) runs when a `v*` tag is pushed:

- Both `ci.yml` and `sanitize.yml` must pass on the tagged revision before packaging starts, including for prereleases.
- **`package`** builds the portable preset with tests disabled, installs it and adds `README.md`, `DEVELOPMENT.md` and `ARCHITECTURE.md` before generating `pash-files.txt`. The archive is a ZIP on Windows and a gzipped tar archive elsewhere. The job unpacks it, checks the version and plugin loading, and exercises portable upgrades and rollback. Stable releases also pass through `tests/integration/install.py` using the actual archive.
- **`publish`:** signs the update manifest and attaches it, its signature, `SHA256SUMS` and the archives to the tag's GitHub release. It creates the release with generated notes, or replaces the files when the release already exists. A tag with a `-` (`v1.2.0-rc1`) becomes a pre-release of `1.2.0`.

**Self-update.** The shell uses curl over HTTPS to read GitHub's latest stable release. It compares the numeric tag with the compiled version and escapes terminal controls in the release notes before rendering headings, bullets, bold text, inline code and links. The renderer keeps URLs visible and respects the console's color policy. Only confirmed portable updates fetch assets. Official builds always use the embedded public key. Portable test builds without one require a trusted `PASH_UPDATE_PUBLIC_KEY` environment value for GitHub installation. The shell verifies an Ed25519 signature using Monocypher, checks the exact target, size and SHA-256, then streams individual members from tar into a private staging directory. Archive names must match the signed inventory. Portable shared libraries use unversioned regular files.

Creating `.pash-update/` locks the installation. The shell copies the installed helper or uses the verified staged helper if the installed one is missing or damaged. The standalone helper checks the incoming files against their hashes, rejects unsafe paths and refuses collisions with unrelated files. It warns about missing or modified installed files. Before writing the journal it saves both inventories, records absent files under `missing/` and records an absent plugin directory with `no-plugins`. Recovery uses these markers to remove files added by a repair and restore the original directory layout. The helper moves existing managed files aside, moves staged files into place, then checks the installed version and Git plugin in a fresh process with an isolated home. A failed check restores the backups. On Windows the helper waits for the parent to exit first and leaves its running copy and a `finished` marker. The next normal launch removes both, reports the result once on stderr and removes the empty work directory. Internal probes and clipboard helpers skip cleanup. See README.md for interrupted-installation recovery.

`CMakePresets.json` follows cloader's, and `.clang-format` is cloader's.

---

## 14. Risks and upstream issues

| # | Issue | Impact | Mitigation |
|---|---|---|---|
| 1 | cloader's Windows loader (`NativeLoaderWindows.cpp`) is merged into `main`, but it calls the ANSI `LoadLibrary`. pash's Windows code paths have not been built or run yet. | Non-ASCII install paths fail on Windows. Windows-only bugs surface only in CI. | Upstream: `LoadLibraryExW` with wide paths. Watch the Windows CI job. |
| 2 | **Macro bug (verified):** `_CLOADER_GET_SYMBOL_NAME_3..5` join namespaces with a single `_` (`…_a_b__C`), while `ResolveSymbolName` maps every `:` to `_` (`a::b::C` → `…_a__b__C`). | `DECLARE_CLOADER_NEW_INSTANCE(a, b, C)` is never found. | pash uses the un-namespaced `PashPlugin` symbol (§9.2). Fix upstream to use `__` between namespaces. |
| 3 | ~~cloader misbehaves as a subproject.~~ **Fixed upstream** (cloader `ae93db1`): top-level-only settings are guarded with `PROJECT_IS_TOP_LEVEL`, install rules sit behind `CLOADER_INSTALL` (off as a subproject), and `cloader::headers` replaces pash's own headers target. | — | pash's workarounds are gone. tinyxml2 still runs `include(CTest)` unconditionally, which adds `BUILD_TESTING` and the CTest dashboard targets to pash's build; it is harmless, because pash uses `PASH_BUILD_TESTS`. |
| 4 | Every `dlopen` failure becomes `FileNotFoundException`. `dlerror()` is only logged with `CLOADER_LOG`. | Unhelpful plugin errors. | Pre-check files and permissions in `PluginManager`; set `CLOADER_LOG` under `-vv`. Upstream: include `dlerror()` in the exception message. |
| 5 | `UnloadLibrary` uses a static map, and `ClassLoaderBase` unloads in its destructor. | A crash at exit if loaders are destroyed during static destruction. | Explicit `Shell::Shutdown()` (§9.5). |
| 6 | `cloader::Loadable` now has `CLOADER_EXPORT` (default visibility), but still no key function. | Cross-library `dynamic_cast` can still be fragile on libc++. | `ClassLoader<Loadable>` plus a typed handshake pointer (§9.4); covered by the Clang + libc++ CI job. |
| 7 | The plugin interface is a C++ ABI. | Mismatched toolchains crash. | Handshake with API version and ABI tag (§9.3); plugins built in-tree. |
| 8 | Argon2id at 64 MiB × 3 passes takes about 0.3–0.6 s. | Every one-shot vault command pays this. | Acceptable for v1. A key-caching agent can slot into the unlock chain later (§15). |
| 9 | Secrets in `std::string` can't be wiped reliably. | Values may linger in freed memory. | Core wipes values on overwrite, removal, field-storage growth and entry destruction, and parses the payload straight from secure memory with its own reader (§6.3). Copies made elsewhere, such as by plugins, remain. Core dumps are disabled. A secure allocator is a possible follow-up. |
| 10 | Importing from PassBashPro needs a working PassBashPro (Windows) to run `order 66`, and the dump is a plaintext file. | Users without the old program can't migrate; a forgotten dump leaks every secret. | Documented in §6.8. The proposed command should warn about plaintext copies. |
| 11 | PassBashPro never set a console code page, so dumps from a non-UTF-8 Windows console (such as GBK) hold text that is not UTF-8. Unverified on a real dump. | `ParsePlainXml` rejects such values, naming the field. | `import-legacy` (Phase 4) can transcode with `MultiByteToWideChar` before parsing, for example with an `--encoding` option. |
| 12 | `flock` is unreliable on network filesystems such as NFS, where it may fall back to per-process `fcntl` locks. | Two pash processes may write the same vault at once. | `Save` refuses to overwrite a file that changed since it was read (`ConflictError`). Keep `PASH_HOME` on a local disk; documented. |
| 13 | `git sync`, `init` and a change of remote hold the vault's exclusive lock while git talks to the network, credential prompts included. | Another pash process waits, then is "in use" (exit 5). | Acceptable for v1, and documented: nothing else touches pash.db meanwhile. Shared-lock subcommands (`status`, `log`) are unaffected. |
| 14 | git writes files in place on a fast-forward or `--take-remote`, not atomically. | A crash then can leave a partial `pash.db`. | The incoming vault's header is checked first, the current one is copied to `pash.db.bak`, and the version before is in git's history. |
| 15 | A remote is trusted with the ciphertext, the history and its metadata: commit times and `pash@DEVICE`. | It learns when and from which device the vault changed, never what. | Messages never name entries. The ciphertext is authenticated, and its header checked before use. |
| 16 | The `git` plugin's Windows code (program lookup, read-only pack files, Ctrl-C handling while git runs) has not been built or run yet. | Windows-only bugs surface only in CI. | Watch the Windows CI job. |

---

## 15. Roadmap

| Phase | Scope | Done when |
|---|---|---|
| **0: plumbing** (done on Linux) | CMake helpers, vendors (add CLI11 and Monocypher), presets, CI matrix; the SDK's plugin, command, argument-spec and handshake types (CLI11 private to the shell); plugin manager; one-shot dispatch; `help`, `version`, `plugins`; a `git` plugin skeleton. Open: upstream cloader fixes for §14 risks 1, 2 and 4 | An empty `pash` plus an empty plugin build, load and run on all three operating systems. Met on Linux (GCC, Clang); macOS and Windows are covered only by CI, which has not run yet. |
| **1: algo + core** (done on Linux) | algo: secure memory, Argon2id, XChaCha20-Poly1305. core: model, `VaultPath`, transactions, codec, container v1, `VaultStore`, atomic save, lock, PassBashPro XML reader | `algo` and `core` tests green. Met on Linux (GCC, Clang with ASan and UBSan); the Windows and macOS file and lock code is covered only by CI. |
| **2: console** (done on Linux) | Terminal (POSIX and Windows), key decoding, colors and styled output, PS1, line editor and multi-line text area, prompts and hidden input, spinner and progress bar, tables and trees; `--color` in the shell | The fake-terminal tests are green, and the REPL demo works on all three operating systems. Met on Linux (GCC; Clang with ASan, UBSan and TSan), where the demo was also driven through a pseudo-terminal, under bash job control included; macOS and Windows are covered only by CI. |
| **3: sdk + shell** (done on Linux) | SDK headers, paths, config, profiles, session and unlock chain, registry, dispatcher, one-shot, REPL with lazy unlock and completion, nested shells, clipboard and its clearing helper, plugin manager, built-ins | `pash profile create`, `pash help`, the plugin load tests and the access-gating tests pass. Met on Linux (GCC, and Clang, both also with ASan and UBSan), with the REPL also driven through a pseudo-terminal. |
| **4: plugins** (under way) | 1. navigation and nodes: done. `ls`, `tree`, `find`, `cat`, `touch`, `mkdir`, `mv`, `rm` and `echo` are plugins; `cd`, `pwd`, `set`, `unset`, `flush` and `config` are built-ins; `rename` is `mv`<br>2. fields and `edit`: done. Positions from 0, a note per entry, `edit` one-shot and as a form (§5.7), plugin settings (`cat.results`)<br>3. `generate`, and `clip` (a built-in): done, `generate --set` too<br>4. `git`: done. `init`, `clone`, `remote`, `status`, `log`, `commit`, `sync` and `merge`, on a process service, profile drafts, copies of a vault and an after-save hook in the SDK, and a three-way merge in core<br>5. `export`, `import`, `archive`<br>6. `import-legacy` | The feature-parity table (§12.3) is covered |
| **5: polish** | `pash completion` for Fish, packaging (deb/rpm, Homebrew, zip), batch mode, optional key-caching agent, secure allocator | |

---

## Appendix A: PassBashPro plaintext dump

This is what `core::legacy::LoadPlainXml` reads (§6.8). It was reconstructed from the PassBashPro sources: `exec/function/exec_order.cpp`, `core/PashDoc.cpp`, `utility/PassDocUtil.cpp` and `utility/xml.cpp` under `PassBashPro/src/`.

**Where it comes from.** After logging in, `order 66` saves the decrypted document with tinyxml2 as `<username>.xml` in PassBashPro's **working directory** (`PashDoc::DebugSave`). `PASH_CHEAT` is hard-coded to 1 in `inc/common/Macros.h`, so every PassBashPro build has this command. `order 99` loads such a file back into PassBashPro.

**Format.** The same XML document PassBashPro keeps encrypted in its `data` file, pretty-printed:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<Group name=".">
    <Group name="work">
        <Item name="github">
            <Entry key="Username" value="tony" weight="4"/>
            <Entry key="Password" value="s3cret" weight="8"/>
        </Item>
    </Group>
</Group>
```

- The root is a `<Group>` named `.`.
- `<Group>` holds `<Group>` and `<Item>` children; `<Item>` holds only `<Entry>` children.
- `weight` is an integer used for display order and may be missing, which PassBashPro reads as 0. pash sorts fields by (`weight`, `key`) and then drops the attribute.
- There is no integrity check beyond "the XML parses". `<Item>`s holding a `<Group>` exist because of an old PassBashPro bug, and duplicate keys because `setk` never checked.
- The reader renames duplicate keys and reports each rename. It rejects anything else with a `FormatError` naming the path and line: unknown elements, a `<Group>` inside an `<Item>`, missing `name` or `key`, a non-numeric `weight`, duplicate sibling names, and names or values pash does not accept, including text that is not UTF-8.

**Not read.** PassBashPro's encrypted profile files (`.pash/<username>/config` and `data`, XTEA with an MD5-derived key) are not supported. `ProfileStore` only recognises them, to point to `import-legacy`.
