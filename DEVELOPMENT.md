# PassBash Development Guide

See [ARCHITECTURE.md](ARCHITECTURE.md) for the full design: components, the plugin ABI, the
permission model and the vault format.

## Directory Structure

### Installation

Windows, and portable installs on any OS (see [ARCHITECTURE.md §11.2](ARCHITECTURE.md#112-install-and-build-layout)):

```
pash-install-directory/
  |-- pash(.exe)                      # main executable
  |-- pash-core / pash-console / pash-sdk (.dll/.so/.dylib)   # shared libraries used by pash and plugins
  |-- plugins/                        # one command per plugin
  |     |-- ls.dll/so/dylib           # example plugin
  |     |-- cat.dll/so/dylib
  |     |-- git.dll/so/dylib
  |     \-- ...
  \-- (vault/)                        # only in portable mode, see below
```

On Linux and macOS a normal install follows the FHS instead:

```
<prefix>/bin/pash
<prefix>/lib/pash/libpash-{core,console,sdk}.so
<prefix>/lib/pash/plugins/{ls,cat,git,...}.so
```

The build tree mirrors the install tree, so the freshly built `pash` runs without installing.

### User data

User data lives in the **data home** (`PASH_HOME`), resolved in this order:

1. `--home <dir>`
2. the `PASH_HOME` environment variable
3. **portable mode**: the directory containing the executable, if it has a `vault/` folder
4. the OS default: `$XDG_DATA_HOME/pash` (Linux), `~/Library/Application Support/pash`
   (macOS) or `%APPDATA%\pash` (Windows)

```
<PASH_HOME>/
  |-- pash.conf                       # optional settings
  |-- plugins/                        # user plugins (only with allow-user-plugins = true)
  \-- vault/                          # profiles
        |-- username1/
        |     |-- (.git/)             # if git sync is enabled
        |     |-- pash.db             # encrypted password database
        |     |-- pash.db.bak         # previous version
        |     \-- pash.lock           # lock file for concurrent access
        \-- username2/
```

Plugins are never loaded from the current directory or from inside `vault/`, because
profiles are git-synced.
