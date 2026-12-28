# PassBash developer guide

Start here to build pash, run it without touching your own vault and make your first change. The [contribution guide](../CONTRIBUTING.md) covers forks, bug reports and pull requests. New to pash? Try the [user guide](USER_GUIDE.md).

- [🚀 Build and run](#build-and-run)
- [🧭 Find the right code](#find-the-right-code)
- [🧪 Test a change](#test-a-change)
- [🧩 Write and test a plugin](#write-and-test-a-plugin)
- [📐 Development practices](#development-practices)
- [⚙️ Build options and installation](#build-options-and-installation)
- [📚 Build the documentation](#build-the-documentation)
- [📦 Installer development](#installer-development)
- [🛠️ Maintainer tasks](#maintainer-tasks)

## Build and run

### Prerequisites

Use Git, CMake **3.25 or newer** (preset format 6), a C compiler and a C++20 compiler with a standard library providing `<format>`. The project declares a 3.21 minimum for CMake itself. The preset commands below need 3.25. Use Python 3.9+ for the installer and release scripts.

| System | Suggested setup |
|---|---|
| Linux | Install GCC 13+ and matching libstdc++, Make or Ninja, Git and CMake. On Ubuntu 24.04, use `sudo apt install build-essential cmake git python3`. For Clang with libc++, also install `libc++-dev` and `libc++abi-dev` and select `-stdlib=libc++` for compilation and linking. |
| macOS | Run `xcode-select --install` for Apple Clang, Git and Make. Use a recent Xcode toolchain with `<format>`. Install CMake separately, for example `brew install cmake` if you use Homebrew. |
| Windows | Use an up-to-date Visual Studio 2022 with **Desktop development with C++**, MSVC, Windows SDK and CMake tools. Install Git for Windows. Open Developer PowerShell for VS 2022. |

Run `git --version` and `cmake --version`. If CMake rejects the preset version, check which copy is on PATH. A missing `<format>` error usually means the standard library needs updating too.

### Get the sources and build

For a contribution, clone your own fork as described in the contribution guide. For a local read-through, use the upstream repository.

```sh
git clone --recurse-submodules https://github.com/lantasmatic/pash.git
cd pash
```

If you already cloned the project, run `git submodule update --init --recursive` from the root. Run it again when a branch changes the pinned dependencies. A source archive can omit those dependencies. The first test configuration fetches doctest over the network. Debug, Release, Sanitize, and custom builds share its source under `build/_deps/` and compile it separately.

Run the following from the directory containing `CMakePresets.json`.

```sh
cmake --preset debug
cmake --build --preset debug --parallel 4
ctest --preset debug
```

Expect a debug executable under `build/debug/bin` and a CTest summary with no failures. Reduce parallelism on machines short of memory. If you change compiler or generator, use a fresh build directory to avoid cached settings.

### Run an isolated copy

To reproduce a bug with made-up data, open a terminal in an empty folder and run the installed pash with both overrides.

```sh
pash --config ./test.conf --home ./test-data
```

`--config` selects separate settings and `--home` keeps practice profiles in a separate data directory. Check both paths with `config --path` and `config --home` inside pash. Repeat both options on every launch.

For repeated tests of a local build, open a fresh terminal in the project root and set the equivalent environment variables below. They apply to that terminal and its children. Close the terminal when done. The scratch folder may persist, so use only fictional data.

**Linux and macOS (Bash or Zsh)**

```sh
export PASH_HOME="$(mktemp -d)"
export PASH_CONFIG="$PASH_HOME/test.conf"
export PASH_CLIPBOARD=none
build/debug/bin/pash --version
build/debug/bin/pash plugins
build/debug/bin/pash
```

**Windows PowerShell**

```powershell
$env:PASH_HOME = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $env:PASH_HOME | Out-Null
$env:PASH_CONFIG = Join-Path $env:PASH_HOME "test.conf"
$env:PASH_CLIPBOARD = "none"
.\build\debug\bin\pash.exe --version
.\build\debug\bin\pash.exe plugins
.\build\debug\bin\pash.exe
```

Check that the banner shows your temporary folder and `plugins` lists the bundled commands as loaded. Create a practice profile, then enter these lines in pash. You should see a masked password. Clipboard commands are intentionally unavailable in this session.

```text
mkdir -p /work
generate --set /work/demo password
cat /work/demo
exit
```

## Find the right code

```text
terminal → shell (parse, authorize, dispatch, save)
             ├── built-ins
             └── plugins → SDK → core → algo
                               → console
```

| Where | Responsibility | Useful starting point |
|---|---|---|
| `pash/shell` | Profiles, command dispatch, sessions, plugins, updates | `src/Dispatcher.cpp`, `src/builtins/` |
| `plugins` | One loadable command per directory | `echo` for arguments, `ls` for reading, `edit` for writing |
| `pash/sdk` | Interfaces shared by host and plugins | `Command.h`, `Context.h` and `ArgSpec.h` |
| `pash/core` | Tree, paths, transactions, encrypted files | `Vault.h` and `VaultStore.h` |
| `pash/console` | Terminal input, rendering and prompts | `ConsoleIO.h`, `Prompts.h` and `tests/console/FakeTerminal.h` |
| `pash/algo` | Secret buffers, password generation and cryptographic operations | `SecureString.h` and `Password.h` |
| `scripts` and `.github/workflows` | Installation, signing and automation | `install.sh`, `install.ps1` and `release.yml` |

Public headers live under `pash/COMPONENT/include/pash/COMPONENT/`. See the [architecture](ARCHITECTURE.md) for design decisions and the [API reference](https://lantasmatic.github.io/pash/topics.html) for contracts.

💡 For a small first change, trace `echo -n hello` from `EchoCommand::Define` through `Run` into `tests/commands/TestEcho.cpp`. Add a case for your change, rebuild, then run `ctest --preset debug -R '^unit-commands-echo$' --no-tests=error`. Use `git diff` to review it before running the full suite.

## Test a change

Rebuild before running CTest. Use `ctest --preset debug -N` to list the available tests. Add `--no-tests=error` to filters so a typo cannot look like a passing test. To run the sanitizer configuration on Linux or macOS:

```sh
cmake --preset sanitize
cmake --build --preset sanitize --parallel 4
ctest --preset sanitize
```

For debugging, launch the debug executable under your debugger with a scratch directory for `PASH_HOME`, a file inside it for `PASH_CONFIG`, `PASH_CLIPBOARD=none` and the command as arguments. Set a breakpoint in `Dispatcher::Dispatch` or the command's `Run`. Make and Ninja builds generate `compile_commands.json` in the build directory for clangd.

Every unit test file is its own CTest test, named `unit-<suite>-<file>`: `tests/shell/TestClipboard.cpp` is `unit-shell-clipboard`, `tests/console/TestKeyDecoder.cpp` is `unit-console-key-decoder`. They all run the one `pash-unit-tests` binary, filtered to that file. The integration tests are `cli-*`.

```sh
ctest --preset debug -R '^unit-shell-'        # one suite
ctest --preset debug -R '^unit-shell-config$' # one file
ctest --preset debug -j 8                     # in parallel
```

The bundled plugins are tested by `tests/commands/Test<Plugin>.cpp` (`unit-commands-ls`, ...) through a real shell in-process that loads them from the build tree, so a plugin left out of `PASH_PLUGINS` takes its tests with it.

### Keeping tests isolated

- Unit tests use temporary data homes, and a fake clipboard (`ShellHooks` in `pash/shell/src/Shell.h`).
- Each CLI integration case gets its own user home and data home under the build tree, and `PASH_CLIPBOARD=none`.
- CLI integration tests avoid terminal prompts that would block unattended runs. Passwords come from `--password-stdin`, and destructive steps pass `--yes` or `-f`. The prompts themselves are tested against a fake terminal.
- The `git` plugin is tested against real git (`unit-commands-git`, and `cli-git` where CMake finds git): remotes are bare repositories in temporary directories, never a network. git runs without your configuration (`GIT_CONFIG_GLOBAL` points at a test file, `GIT_CONFIG_NOSYSTEM=1`), your credential helpers or askpass programs, and is told never to ask (`GIT_TERMINAL_PROMPT=0`). Without git installed, those cases pass without checking anything.

### Exercise Git sync locally

In a fresh Bash session at the project root, use two temporary homes and a local bare Git repository. The literal passwords here are disposable test data. Run the lines individually. The sync from `q` should stop because both devices edited their vaults. Continue with the merge.

```sh
scratch="$(mktemp -d)"
export PASH_CONFIG="$scratch/test.conf"
export PASH_CLIPBOARD=none
p() { build/debug/bin/pash --home "$scratch/first" "$@"; }
q() { build/debug/bin/pash --home "$scratch/second" "$@"; }
printf 'correct horse\n' | p --password-stdin profile create alice
printf 'correct horse\n' | p --password-stdin mkdir /work
git init -q --bare "$scratch/remote.git"
p git init "$scratch/remote.git" && p git sync
q git clone "$scratch/remote.git" alice
printf 'correct horse\n' | p --password-stdin touch /work/from-p && p git sync
printf 'correct horse\n' | q --password-stdin touch /work/from-q && q git sync   # stops: both changed it
printf 'correct horse\n' | q --password-stdin git merge && q git sync
p git sync && p git log
```

`--password-stdin` reads the master password from the first line of stdin; without it, pash asks on the terminal. `edit --stdin` reads the value from the line after it.

`PASH_CLIPBOARD` chooses the clipboard: `auto` (the default), `none`, or one of `windows`, `pbcopy`, `wl-copy`, `xclip`, `xsel` and `osc52`. On WSL, `wl-copy` (package `wl-clipboard`) works with WSLg, and its clipboard is the Windows one.

### Console

The console library (`pash/console`, [architecture](ARCHITECTURE.md), section 8) comes with an interactive demo, built with the tests and never installed. Run it in a real terminal to try the line editor, prompts, colors and progress widgets, and use its `keys` command to see which key events a terminal sends:

```sh
build/debug/tests/pash-console-demo     # Windows: next to pash.exe
```

The unit tests drive the console through `tests/console/FakeTerminal.h`, which replays scripted input, and check what was drawn on `tests/console/Screen.h`, a small xterm emulator:

```cpp
test::FakeTerminal terminal({ 40, 10 });          // 40 columns, 10 rows
terminal.Type("helo").Type("\x1b[D").Type("l").Type("\r");
std::istringstream unused;
console::LineEditor editor(&terminal, unused);
CHECK(editor.ReadLine("> ").text == "hello");
CHECK(terminal.screen.Row(0) == "> hello");
```

Each `Type()` is one read: the decoder flushes at its end, so `Type("\x1b")` is the Escape key while `Type("\x1b" "b")` is Alt-B. Hidden internals (`EditBuffer`, `Renderer`) are compiled into the unit tests directly.

## Write and test a plugin

In a practice checkout, add a command that greets a name without unlocking a vault. Work from the repository root. Use the default `PASH_PLUGINS=all`. These three files are an exercise. Keep them out of unrelated pull requests.

### 1. Declare the target

Create a directory `plugins/hello`. In `plugins/hello/CMakeLists.txt` put:

```cmake
pash_add_plugin(hello SOURCES plugin.cpp NO_INSTALL)
```

This builds a module named `hello` linked to `pash::sdk`. `NO_INSTALL` keeps the exercise in the build tree. Omit it for a plugin intended for distribution.

### 2. Register the command

Save this as `plugins/hello/plugin.cpp`. The only Pash header a plugin needs is `<pash/sdk/sdk.h>`. It exposes helpers such as `console::EscapeControls` in their original namespaces.

```cpp
#include <pash/sdk/sdk.h>

#include <ostream>
#include <string>

namespace
{

using namespace pash;

class HelloCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("name", "Who to greet").Required();
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        ctx.GetConsole().Out() << "Hello, " << console::EscapeControls(*args.Get("name")) << "!\n";
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "hello",
        .summary = "Greet someone",
        .category = std::string(sdk::category::Shell),
        .aliases = {},
        .access = sdk::Access::None,
        .flags = sdk::CommandFlag::None,
    };
};

class HelloPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "hello", PASH_VERSION, "A first command" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    HelloCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(HelloPlugin)
```

The host calls `Define` at registration and uses the same spec for help and parsing. `Required()` lets `Run` rely on the name being present. The registrar borrows the command, so the plugin owns it as a member. Even a greeting can contain terminal controls. Escape user text before displaying it.

### 3. Test both paths

Add `tests/commands/TestHello.cpp`. The file name selects the plugin target.

```cpp
#include "CommandTest.h"

using namespace pash;
using namespace pash::shell::test;

TEST_CASE("hello greets one person without requesting a password")
{
    CommandFixture f;
    CHECK(f.Run({ "hello", "Alice" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "Hello, Alice!\n");
    f.ClearOutput();
    CHECK(f.Run({ "hello" }) == sdk::ExitCode::Usage);
    CHECK(f.source->requests.empty());
}
```

### 4. Build and try it

Run configure again so CMake discovers the new directory. Build the full preset so the host, module and test executable all match.

```sh
cmake --preset debug
cmake --build --preset debug --parallel 4
ctest --preset debug -R '^unit-commands-hello$' --no-tests=error
```

With the scratch environment from the quick start still active, run these commands. In PowerShell use `.\build\debug\bin\pash.exe` for the executable.

```sh
build/debug/bin/pash plugins
build/debug/bin/pash help hello
build/debug/bin/pash hello Alice
```

✅ Look for `loaded` beside `hello`, help that mentions `NAME` and the output `Hello, Alice!`. Running `hello` without a name should give a usage error. If the module is missing, check the selected plugins and the loader's report. Use `-vv` before `plugins` for extra diagnostics. Only use `--plugin-dir` with trusted development directories.

### Next steps

- Compare `plugins/echo` for flags and repeated words. Look at `tests/plugins/good.cpp` for `sdk::SimpleCommand` and subcommands. Declare options in `ArgSpec`. CLI11 belongs to the shell.
- Follow `plugins/ls` for `Access::Read`, relative paths and `sdk::ui::PrintResults`. Study `plugins/generate` for a command that requests `Write` only for `--set`.
- A setting belongs to a plugin, for example `cat.results`. Declare it with `spec.Setting` so `config --keys` and help describe it. Validate on read too, since users can edit `.pash.conf` by hand. See `sdk::BoolSetting`.
- For forms, see `plugins/edit/Form.cpp`. Use `console::ListView` and `PromptOptions` with `ctx.IdleTimeout()`. Test input with `CommandFixture::Keys()` and `input`. Enable `recordScreens` to inspect the display before each key.
- For a real contribution, document usage in the plugin's README, add it to the plugin index and update the user guide and tests.

## Development practices

- **Choose the smallest layer.** Keep UI in the shell, console and commands. Core models vaults without knowing about terminals or profiles. Keep algorithm helpers stateless. Put operating-system calls in platform files.
- **Respect object lifetimes.** Use RAII for locks, drafts and temporary resources. Borrow `Context` and parsed arguments only during dispatch. Store paths across edits and look up nodes again. A rollback replaces the tree. Avoid retaining references to fields after modifying an entry.
- **Declare the minimum access.** Use `None` for help-like commands, `Profile` for profile files, `Read` for inspecting the vault and `Write` for mutations. `Required` and `Flags` can raise requirements after parsing. Mark destructive operations for confirmation. Plugins run in-process with full trust.
- **Let the host commit.** Use `ctx.EditVault()` in a write command. Return `Ok` on success. A failure or exception before commit rolls back the vault. Use `ctx.AfterSave` for effects that must follow a successful save, such as a Git commit. Report a callback failure accurately because the vault stays saved.
- **Keep secrets out of diagnostics.** Use hidden prompts and short-lived `algo::SecureString` buffers. Don't copy secrets into ordinary strings, logs, exceptions or test snapshots unnecessarily. Check `ClipboardResult` before promising automatic clearing. Send data to `Out()` and errors to `Err()`. Escape untrusted text with `console::EscapeControls` or SDK UI helpers.
- **Preserve the plugin boundary.** Build modules with the host's toolchain, standard library and configuration. Avoid non-trivial globals and static registrars that would run before the handshake. Export once per module. Keep registered objects alive until shutdown. Use SDK and core error types for user-facing failures and actionable hints.
- **Test outcomes.** Check success, invalid input, cancellation and relevant permission failures. Assert exit status, both streams and persisted state. Use fake terminals, disposable homes and local Git remotes. A skipped Git case gives no assurance about synchronization.
- **Keep changes reviewable.** Format just the C++ files you changed, for example `clang-format -i plugins/hello/plugin.cpp tests/commands/TestHello.cpp`. The repository's `scripts/format.sh` rewrites the entire source tree. Avoid unrelated regeneration and changes inside dependency submodules.

For public APIs, document the caller's contract on the declaration. Explain ownership, invalidation, units, side effects and errors when relevant. Use `@brief` and add `@param`, `@return`, `@throws` or `@warning` for non-obvious behavior. Link related types with `@see`. Keep examples free of real credentials.

## Build options and installation

| Preset | Purpose | Tests | Layout |
|---|---|---|---|
| `debug` | Everyday development | Yes | OS default |
| `release` | Optimized build | Yes | OS default |
| `sanitize` | Debug with AddressSanitizer and UndefinedBehaviorSanitizer (MSVC supports address only) | Yes | OS default |
| `portable` | Single-folder release build | No | Portable |
| `distrib` | Linux and macOS distribution build | No | FHS |
| `docs` | Documentation target on Linux and macOS | No | HTML in `build/docs/html` |

Each preset uses `build/PRESET`. A local portable build works on all three systems. Run the following from the project root.

```sh
cmake --preset portable
cmake --build --preset portable --parallel 4
cmake --install build/portable --config Release --prefix install/portable
```

Launch `install/portable/pash` or `.\install\portable\pash.exe`. Local builds can check GitHub for releases. Installing a GitHub release requires a portable package with a matching inventory and a trusted release public key. See the next section for offline testing.

#### Test a portable update offline

After building the portable preset, create a disposable installation, an unsigned archive and its manifest in a fresh directory. The script runs the install step for you.

```sh
# Pack a local portable release
rm -rf install/local
python3 scripts/pack_local.py build/portable install/local

# Set a temporary config and home for the test run
export PASH_CONFIG=install/pash.local.conf
export PASH_HOME=install

# Substitute the package directory printed by the script. On Windows use pash.exe.
program=install/local/pash-<version>-linux-x64/pash
$program update --local install/local --force --check
$program update --local install/local --force
```

Only use packages you built and trust. `--local DIR` reads from the given directory relative to the working directory, without contacting GitHub. Only portable builds without an embedded key can install unsigned updates. The updater still checks the archive and file hashes, but these cannot authenticate an unsigned package. The example uses `--force` to reinstall the same build. This flag also permits downgrades. Omit it to accept only newer versions. On Windows, start pash again to see the result.

#### Test a GitHub update from a local package

Use the disposable installation created above. For a build without an embedded key, obtain the trusted 64-digit hexadecimal public key from the maintainer or the repository's `PASH_UPDATE_PUBLIC_KEY` Actions variable. Supply it to the update command for this run only.

```sh
PASH_UPDATE_PUBLIC_KEY="<trusted release public key>" $program update --force
```

Omit `--local` to fetch the latest stable GitHub release. Signature verification is mandatory even with `--force`. A build configured with `-DPASH_UPDATE_PUBLIC_KEY=...` always uses its embedded key and refuses unsigned local updates. After installing an official release, use a fresh local package to resume unsigned testing.


For the Unix directory layout on Linux or macOS, install into your account:

```sh
cmake --preset distrib
cmake --build --preset distrib --parallel 4
cmake --install build/distrib --prefix "$HOME/.local"
```

The executable is `~/.local/bin/pash`. For a system-wide installation, omit `--prefix` to use the configured prefix (normally `/usr/local`). Elevate only the install step if needed. Windows supports only the portable layout.

To select plugins, pass `-DPASH_PLUGINS="ls;cat;git"` at configure time. Restore the default with `cmake --preset debug -DPASH_PLUGINS=all`. Use a fresh build tree when comparing plugin sets because old modules can remain in the output directory after targets disappear.

### CMake options

| Option | Default | Meaning |
|---|---|---|
| `PASH_BUILD_TESTS` | `OFF` (`ON` for debug, release and sanitize) | Build the unit tests, the test plugins and the integration tests |
| `PASH_BUILD_DOCS` | `OFF` (`ON` for docs) | Configure the `pash-doc` target on Linux or macOS |
| `PASH_PLUGINS` | `all` | Plugins to build: `all`, a list such as `"ls;cat;git"`, or `""` for none |
| `PASH_LAYOUT` | `fhs` on Unix, `portable` on Windows | Install layout, see the directory layout below |
| `PASH_GITHUB_REPOSITORY` | `lantasmatic/pash` | GitHub owner and repository used for the project homepage, release checks and downloads |
| `PASH_SANITIZERS` | empty | Sanitizers for every target, vendors included: a list of `address`, `undefined`, `leak`, `thread` (GCC, Clang). MSVC supports `address` only. `thread` cannot be combined with `address` or `leak`. |

Source files are found with `file(GLOB … CONFIGURE_DEPENDS …)`, so a new `.cpp` or `.h` under a component's `include/` or `src/` is built without editing CMake. Platform-specific files go in `src/posix/` or `src/windows/`. Every platform compiles them, so each one wraps its contents in `#ifdef PASH_PLATFORM_POSIX` or `#ifdef PASH_PLATFORM_WINDOWS`.

Platform tests always use the macros the top-level `CMakeLists.txt` defines, never compiler macros such as `_WIN32` or `__APPLE__`:

| Macro | Platform |
|---|---|
| `PASH_PLATFORM_WINDOWS` | Windows |
| `PASH_PLATFORM_MACOS` | macOS |
| `PASH_PLATFORM_LINUX` | Linux |
| `PASH_PLATFORM_POSIX` | macOS and Linux |

CMake code tests the variables of the same names.

### Directory layout

#### Installation

Windows, and portable installs on any OS (see [architecture](ARCHITECTURE.md), section 11.2):

```
pash-install-directory/
  |-- pash(.exe)                      # main executable
  |-- pash-updater(.exe)              # standalone installer and recovery tool
  |-- pash-files.txt                  # official release inventory
  |-- pash-core / pash-console / pash-sdk (.dll/.so/.dylib)   # shared libraries used by pash and plugins
  \-- plugins/                        # one command per plugin
        |-- ls.dll/so/dylib           # example plugin
        |-- cat.dll/so/dylib
        |-- git.dll/so/dylib
        \-- ...
```

The FHS layout follows this pattern on Linux. macOS uses `.dylib` extensions.

```
<prefix>/bin/pash
<prefix>/lib/pash/libpash-{core,console,sdk}.so
<prefix>/lib/pash/plugins/{ls,cat,git,...}.so
```

The build tree mirrors the layout under `build/PRESET` (FHS) or `build/PRESET/bin` (portable). On Windows, CMake installs the MSVC runtime DLLs beside the executable.

#### User data

The configuration file is selected by `--config FILE`, then a nonempty `PASH_CONFIG`, then `~/.pash.conf` (`%USERPROFILE%\.pash.conf` on Windows). Relative file paths start at the launch directory.
See [Configuration](../README.md#configuration) for migration from per-home settings.

User data lives in the **data home** (`PASH_HOME`), resolved in this order:

1. `--home <dir>`
2. the `PASH_HOME` environment variable
3. `default-home` in the active configuration file
4. the OS default: `$XDG_DATA_HOME/pash` or `~/.local/share/pash` (Linux), `~/Library/Application Support/pash` (macOS) or `%APPDATA%\pash` (Windows)

```
<PASH_HOME>/
  |-- plugins/                        # user plugins (only with allow-user-plugins = true)
  \-- vault/                          # profiles
        |-- username1/
        |     |-- (.git/)             # if git sync is enabled
        |     |-- pash.db             # encrypted password database
        |     |-- pash.db.bak         # previous version
        |     \-- pash.lock           # lock file for concurrent access
        \-- username2/
```

Plugins are never loaded from the current directory or from inside `vault/`, because profiles are git-synced.

## Build the documentation

On Linux or macOS, install Graphviz (including `dot`) and Doxygen. The configuration fetches Doxygen 1.18.0 when a suitable version isn't available, and downloads the Doxygen Awesome stylesheet. The first docs configuration needs network access for any missing downloads. Later configurations reuse the stylesheet and any downloaded Doxygen binary from `build/_deps/`. Windows contributors can preview Markdown and check the generated site from a Linux environment.

To refresh a download, remove its directory under `build/_deps/` while no builds are running, then configure again. Changing the doctest or Doxygen version selects a new directory automatically. The stylesheet follows the upstream `main` branch and stays cached until you remove `build/_deps/doxygen-awesome-css-main/`.

```sh
cmake --preset docs
cmake --build --preset docs
```

Open `build/docs/html/index.html`. Check `build/docs/doxygen.log` for warnings, follow links from the home page, and check that changed comments appear under the right declarations. For a new guide, add its Markdown file to `PASH_DOC_INPUT_LIST` in `docs/CMakeLists.txt` and link it from a relevant page. The docs workflow publishes the HTML from `main`.

## Installer development

The scripts install or repair a portable copy. They never configure PATH. `scripts/install.sh` reads answers from the controlling terminal so that standard input can carry the script. `scripts/install.ps1` runs in a child scope. Without a terminal, supply a destination as the shell script's argument or via `-InstallDir` on Windows. Keep the README heading **Build from source** because both scripts link to it.

1. Identify the OS and architecture. Match exactly one stable archive in `SHA256SUMS` from the latest release. The archive is named `pash-X.Y.Z-OS-ARCH.tar.gz` or `pash-X.Y.Z-windows-ARCH.zip`.
2. Download from the matching version tag, check the SHA-256 digest and extract into a temporary directory beside the destination. This checks the archive against the published checksum. The separate self-updater checks a signed manifest using the embedded release key.
3. Require the executable and `pash-files.txt`. Check the destination again before moving files. Preserve an existing empty directory. For a nonempty destination, require a portable inventory and confirmation or `--force` / `-Force`. Acquire the `.pash-update` lock and run the downloaded helper with the extracted package in `.pash-update/new`. The helper validates both inventories and owns recovery once started.
4. Clean up staging and print the launch command and shell-specific PATH advice. Account for spaces, quotes and an older copy earlier on PATH.

### Test without installing on your machine

Run this separately from CTest, from the checkout root. The Python harness mocks release downloads, uses temporary directories and checks real archive extraction and checksums. It also tests missing assets, corrupt downloads, destination conflicts and PATH precedence. Unix includes interactive prompts through a pseudo-terminal.

```sh
python3 tests/integration/install.py
```

On Windows the default runner is PowerShell 7 (`pwsh`). Also run the following in **Windows PowerShell 5.1** so the child inherits its module search path. Use `python` if that is the Python 3 command on your system.

```powershell
$env:TEST_POWERSHELL = "powershell.exe"
python3 tests/integration/install.py
Remove-Item Env:TEST_POWERSHELL
```

To exercise a locally packaged **stable** release, append the path of its archive for the current OS and architecture, for example `python3 tests/integration/install.py dist/pash-1.3.3-linux-x64.tar.gz`. This mode executes the installed binary and checks plugin discovery. Use a trusted build. The CI release configurations run the fixture tests on Linux (GCC), macOS and Windows. Stable tag builds also run the archive check.

## Maintainer tasks

The remaining tasks concern distribution and generated files. A normal contribution needs no release key or tag.

### Releases

Pushing a tag `vX.Y.Z` runs `.github/workflows/release.yml`. It builds the `portable` preset on Linux, macOS and Windows, and attaches the archives to the GitHub release of the tag: `pash-X.Y.Z-linux-x64.tar.gz`, `pash-X.Y.Z-macos-arm64.tar.gz` and `pash-X.Y.Z-windows-x64.zip`, with `SHA256SUMS`. The workflow checks the unpacked binary, plugin loading, upgrade and rollback. Stable archives also pass the installer test. Each archive contains one portable folder. The packaging step keeps the three Markdown filenames recognized by existing updaters. Links to the user and contribution guides point to the corresponding commit on GitHub. The tag must match `project(VERSION)` in `CMakeLists.txt`, or the workflow fails. A tag like `vX.Y.Z-rc1` is published as a pre-release.

#### Signing self-updates

Before the first release, generate an Ed25519 key **outside the checkout** on a trusted machine with OpenSSL 3. Store a protected backup and restrict access to release tags and the signing workflow. Keep the same key for subsequent releases. A key change requires a manual upgrade for clients that trust the previous key.

```sh
umask 077
openssl genpkey -algorithm ED25519 -out pash-release.pem
openssl pkey -in pash-release.pem -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'
```

Set the repository Actions variable `PASH_UPDATE_PUBLIC_KEY` to the 64 hexadecimal digits printed above. Put the **entire** PEM file in the Actions secret `PASH_UPDATE_PRIVATE_KEY`. Only the publish job needs the private key. The package jobs embed the public key and test installation, rollback and recovery against disposable copies. The publish job checks the key pair and signs `pash-update.json` as `pash-update.sig` with OpenSSL on Linux. The archives, signed metadata and `SHA256SUMS` must be published together. Local builds without a public key can still check for new releases.

Only a maintainer publishing a release should run the following, replacing `X.Y.Z` with the project version. Pushing the tag triggers publication.

```sh
git tag vX.Y.Z
git push origin vX.Y.Z
```

### Updating the Unicode width table

The cell-width table `pash/console/src/WidthTable.h` is generated. To move to a newer Unicode version, download `EastAsianWidth.txt`, `extracted/DerivedGeneralCategory.txt` and `emoji/emoji-data.txt` from `https://www.unicode.org/Public/<version>/ucd/` and run:

```sh
python3 -I pash/console/tools/gen_width_table.py <version> EastAsianWidth.txt \
    DerivedGeneralCategory.txt emoji-data.txt > pash/console/src/WidthTable.h
```
