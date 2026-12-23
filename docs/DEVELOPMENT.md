# PassBash Development Guide

See [ARCHITECTURE.md](ARCHITECTURE.md) for the full design: components, the plugin ABI, the
permission model and the vault format.

## Building

You need CMake 3.21 or newer, a C++20 compiler with `<format>` (GCC 13+, Clang 17+ or
MSVC 2022), and the submodules:

```sh
git submodule update --init --recursive
```

Configure, build and test with the presets:

```sh
cmake --preset debug          # build/debug, tests enabled
cmake --build --preset debug
ctest --preset debug
```

| Preset | Build type | Layout | Directory |
|---|---|---|---|
| `debug` | Debug | default for the OS | `build/debug` |
| `release` | Release | default for the OS | `build/release` |
| `portable` | Release | `portable` | `build/portable` |
| `sanitize` | Debug, with AddressSanitizer and UndefinedBehaviorSanitizer | default for the OS | `build/sanitize` |

The first configure with tests fetches doctest, so it needs a network connection.

Every unit test file is its own CTest test, named `unit-<suite>-<file>`: `tests/shell/TestClipboard.cpp`
is `unit-shell-clipboard`, `tests/console/TestKeyDecoder.cpp` is `unit-console-key-decoder`. They all
run the one `pash-unit-tests` binary, filtered to that file. The integration tests are `cli-*`.

```sh
ctest --preset debug -R '^unit-shell-'        # one suite
ctest --preset debug -R '^unit-shell-config$' # one file
ctest --preset debug -j 8                     # in parallel
```

The bundled plugins are tested by `tests/commands/Test<Plugin>.cpp` (`unit-commands-ls`, ...)
through a real shell in-process that loads them from the build tree, so a plugin left out of
`PASH_PLUGINS` takes its tests with it.

Tests never touch your own data:

- Unit tests use temporary data homes, and a fake clipboard (`ShellHooks` in
  `pash/shell/src/Shell.h`).
- Every integration case gets its own `PASH_HOME` under the build tree, and
  `PASH_CLIPBOARD=none`.
- Integration tests never reach a terminal prompt, which would wait forever on a machine with a
  controlling terminal. Passwords come from `--password-stdin`, and destructive steps pass
  `--yes` or `-f`. The prompts themselves are tested against a fake terminal.
- The `git` plugin is tested against real git (`unit-commands-git`, and `cli-git` where CMake
  finds git): remotes are bare repositories in temporary directories, never a network. git runs
  without your configuration (`GIT_CONFIG_GLOBAL` points at a test file, `GIT_CONFIG_NOSYSTEM=1`),
  your credential helpers or askpass programs, and is told never to ask (`GIT_TERMINAL_PROMPT=0`).
  Without git installed, those cases pass without checking anything.

Options:

| Option | Default | Meaning |
|---|---|---|
| `PASH_BUILD_TESTS` | `OFF` (`ON` in the presets) | Build the unit tests, the test plugins and the integration tests |
| `PASH_PLUGINS` | `all` | Plugins to build: `all`, a list such as `"ls;cat;git"`, or `""` for none |
| `PASH_LAYOUT` | `fhs` on Unix, `portable` on Windows | Install layout, see [Directory Structure](#directory-structure) |
| `PASH_GITHUB_REPOSITORY` | `lantasmatic/pash` | GitHub owner and repository used for the project homepage, release checks and downloads |
| `PASH_SANITIZERS` | empty | Sanitizers for every target, vendors included: a list of `address`, `undefined`, `leak`, `thread` (GCC, Clang). MSVC supports `address` only. `thread` cannot be combined with `address` or `leak`. |

Source files are found with `file(GLOB … CONFIGURE_DEPENDS …)`, so a new `.cpp` or `.h` under a
component's `include/` or `src/` is built without editing CMake. Platform-specific files go in
`src/posix/` or `src/windows/`. Every platform compiles them, so each one wraps its contents in
`#ifdef PASH_PLATFORM_POSIX` or `#ifdef PASH_PLATFORM_WINDOWS`.

Platform tests always use the macros the top-level `CMakeLists.txt` defines, never compiler
macros such as `_WIN32` or `__APPLE__`:

| Macro | Platform |
|---|---|
| `PASH_PLATFORM_WINDOWS` | Windows |
| `PASH_PLATFORM_MACOS` | macOS |
| `PASH_PLATFORM_LINUX` | Linux |
| `PASH_PLATFORM_POSIX` | macOS and Linux |

CMake code tests the variables of the same names.

The build tree mirrors the install tree, so the freshly built program runs in place:

```sh
build/debug/bin/pash help       # fhs layout
build/portable/bin/pash help    # portable layout
```

Install with the usual CMake command. Only pash's own files are installed; vendored
libraries are static and their install rules are left out.

```sh
cmake --install build/release --prefix ~/.local
```

On Windows the install also copies the MSVC runtime DLLs next to `pash.exe`.

### Releases

Pushing a tag `vX.Y.Z` runs `.github/workflows/release.yml`. It builds and tests the `portable`
preset on Linux, macOS and Windows, and attaches the archives to the GitHub release of the tag:
`pash-X.Y.Z-linux-x64.tar.gz`, `pash-X.Y.Z-macos-arm64.tar.gz` and `pash-X.Y.Z-windows-x64.zip`,
with `SHA256SUMS`. Each archive is one folder that runs from wherever it is unpacked. The tag must
match `project(VERSION)` in `CMakeLists.txt`, or the workflow fails. A tag like `vX.Y.Z-rc1` is
published as a pre-release.

#### Signing self-updates

Before the first release, generate an Ed25519 key **outside the checkout** on a trusted
machine with OpenSSL 3. Store a protected backup and restrict access to release tags and
the signing workflow. Keep the same key for subsequent releases. A key change requires
a manual upgrade for clients that trust the previous key.

```sh
umask 077
openssl genpkey -algorithm ED25519 -out pash-release.pem
openssl pkey -in pash-release.pem -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'
```

Set the repository Actions variable `PASH_UPDATE_PUBLIC_KEY` to the 64 hexadecimal digits
printed above. Put the **entire** PEM file in the Actions secret `PASH_UPDATE_PRIVATE_KEY`.
Only the publish job needs the private key. The package jobs embed the public key and
test installation, rollback and recovery against disposable copies. The publish job
checks the key pair and signs `pash-update.json` as `pash-update.sig` with OpenSSL on Linux.
The archives, signed metadata and `SHA256SUMS` must be published together. Local builds
without a public key can still check for new releases.

```sh
git tag v1.1.0 && git push origin v1.1.0
```

`compile_commands.json` is written to the build directory for editors and clang tools.
Format code with `clang-format` and the repository's `.clang-format`.

## Trying pash

Use a scratch data home, so your real profiles stay out of it:

```sh
alias p='build/debug/bin/pash --home /tmp/pash-try'
printf 'correct horse\n' | p --password-stdin profile create alice
printf 'correct horse\n' | p --password-stdin mkdir -p /work
printf 'correct horse\n' | p --password-stdin edit /work/github user tony
printf 'correct horse\ns3cret\n' | p --password-stdin edit /work/github password --stdin
printf 'correct horse\n' | p --password-stdin generate --set /work/github api-key
printf 'correct horse\n' | p --password-stdin cat /work/github
p generate -n 3
p edit /work/github                # the form, on a terminal
p                                  # the interactive shell, on a terminal
```

Syncing two scratch devices through a local bare repository (no network, no password for git):

```sh
git init -q --bare /tmp/pash-remote.git
p git init /tmp/pash-remote.git && p git sync
alias q='build/debug/bin/pash --home /tmp/pash-try-2'
q git clone /tmp/pash-remote.git alice
printf 'correct horse\n' | p --password-stdin touch /work/from-p && p git sync
printf 'correct horse\n' | q --password-stdin touch /work/from-q && q git sync   # stops: both changed it
printf 'correct horse\n' | q --password-stdin git merge && q git sync
p git sync && p git log
```

`--password-stdin` reads the master password from the first line of stdin; without it, pash
asks on the terminal. `edit --stdin` reads the value from the line after it.

`PASH_CLIPBOARD` chooses the clipboard: `auto` (the default), `none`, or one of `windows`,
`pbcopy`, `wl-copy`, `xclip`, `xsel` and `osc52`. On WSL, `wl-copy` (package `wl-clipboard`)
works with WSLg, and its clipboard is the Windows one.

## Console

The console library (`pash/console`, [ARCHITECTURE.md §8](ARCHITECTURE.md#8-console-terminal-io))
comes with an interactive demo, built with the tests and never installed. Run it in a real
terminal to try the line editor, prompts, colors and progress widgets, and use its `keys`
command to see which key events a terminal sends:

```sh
build/debug/tests/pash-console-demo     # Windows: next to pash.exe
```

The unit tests drive the console through `tests/console/FakeTerminal.h`, which replays
scripted input, and check what was drawn on `tests/console/Screen.h`, a small xterm emulator:

```cpp
test::FakeTerminal terminal({ 40, 10 });          // 40 columns, 10 rows
terminal.Type("helo").Type("\x1b[D").Type("l").Type("\r");
std::istringstream unused;
console::LineEditor editor(&terminal, unused);
CHECK(editor.ReadLine("> ").text == "hello");
CHECK(terminal.screen.Row(0) == "> hello");
```

Each `Type()` is one read: the decoder flushes at its end, so `Type("\x1b")` is the Escape
key while `Type("\x1b" "b")` is Alt-B. Hidden internals (`EditBuffer`, `Renderer`) are
compiled into the unit tests directly.

The cell-width table `pash/console/src/WidthTable.h` is generated. To move to a newer Unicode
version, download `EastAsianWidth.txt`, `extracted/DerivedGeneralCategory.txt` and
`emoji/emoji-data.txt` from `https://www.unicode.org/Public/<version>/ucd/` and run:

```sh
python3 -I pash/console/tools/gen_width_table.py <version> EastAsianWidth.txt \
    DerivedGeneralCategory.txt emoji-data.txt > pash/console/src/WidthTable.h
```

## Writing a Plugin

A plugin is one directory under `plugins/` with one command:

```cmake
# plugins/ls/CMakeLists.txt
file(GLOB ls_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
pash_add_plugin(ls SOURCES ${ls_sources})
```

The plugin includes `<pash/sdk/sdk.h>`, implements `pash::sdk::Plugin` and exports it with
`PASH_EXPORT_PLUGIN(MyPlugin)`. Every subdirectory of `plugins/` with a `CMakeLists.txt` is
picked up automatically. `plugins/echo` is the smallest real example and `plugins/ls` a typical
one, `tests/plugins/good.cpp` uses `sdk::SimpleCommand` with options and subcommands, and
ARCHITECTURE.md §9.10 walks through a complete plugin.

Use `sdk::ui` (`<pash/sdk/Ui.h>`) to show vault data the way the other commands do: node
labels and styles, `PrintResults` for lists that become `$0`–`$9`, `PrintEntry`. It escapes
everything that comes from the vault. Give the command one of the `sdk::category` headings, so
`help` lists it with its kind. Test it in `tests/commands/Test<Plugin>.cpp`, with the
`CommandFixture` of `tests/commands/CommandTest.h`: its `Keys()` script the terminal (with
`recordScreens`, it keeps what the screen showed before each key), and `input` feeds `--stdin`.

A plugin's settings live in `pash.conf` as `<plugin>.<name> = value`. Declare the ones a
command reads in `Define()`, so its help and `config --keys` describe them and `config` checks
new values; read them in `Run()`:

```cpp
spec.Setting("cat.results", "true or false. Keep fields in $0 to $8 and the note in $9", "false", sdk::check::Boolean());
// ...
const bool results = sdk::BoolSetting(ctx, "cat.results", false); // or ctx.Setting(key) for any text
```

For keys and forms, `console::ListView` (`<pash/console/ListView.h>`) draws a list the user moves
through, and the prompts of `<pash/console/Prompts.h>` take `PromptOptions` to ask in its place
(`transient`) and to give up after `ctx.IdleTimeout()`; `plugins/edit/Form.cpp` uses both.

A command declares its arguments in `Define(sdk::ArgSpec&)` and reads them in
`Run(ctx, const sdk::Arguments&)`; the shell does the parsing (ARCHITECTURE.md §9.9):

```cpp
void Define(sdk::ArgSpec& spec) const override
{
    spec.Positional("entry", "Entry to show").Kind(sdk::ValueKind::Entry).Required();
    spec.Flag("show", "-s,--show", "Show sensitive fields");
    spec.Option("depth", "-L", "How deep").Integer(1, 9).Default("2").Placeholder("N");
}

sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
{
    const std::string_view entry = *args.Get("entry");
    const bool show = args.Flag("show");
    const std::int64_t depth = args.Integer("depth");
    // ...
}
```

Plugins do not include or link CLI11.

Rules that keep plugins safe to load (ARCHITECTURE.md §9.1, §9.5):

- Build plugins with the same toolchain and configuration as pash, normally in this tree.
- No non-trivial globals or static registrars: they run when the library is opened, before
  the version handshake.
- The plugin owns its `Command` objects and keeps them alive until `Shutdown()`.

To see why a plugin did not load:

```sh
pash plugins                      # status and reason for every candidate
pash -vv --plugin-dir DIR plugins # also prints cloader's loader log
```

<a id="directory-structure"></a>
## Directory Structure

### Installation

Windows, and portable installs on any OS (see [ARCHITECTURE.md §11.2](ARCHITECTURE.md#112-install-and-build-layout)):

```
pash-install-directory/
  |-- pash(.exe)                      # main executable
  |-- pash-updater(.exe)              # standalone installer and recovery tool
  |-- pash-files.txt                  # official release inventory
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
