# PassBash Renovated

> PassBash (pash) is a light-weight cross-platform command-line password manager.

[![GitHub Release](https://img.shields.io/github/v/release/lantasmatic/pash?label=Release&color=yellow)](https://github.com/lantasmatic/pash/releases/latest)
[![C++ 20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=%2300599C)](https://en.cppreference.com/w/cpp/20)
[![Stars](https://img.shields.io/github/stars/lantasmatic/pash?style=social)](https://github.com/lantasmatic/pash/)

[![CI](https://github.com/lantasmatic/pash/actions/workflows/ci.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/ci.yml)
[![Release Build](https://github.com/lantasmatic/pash/actions/workflows/release.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/release.yml)
[![Docs Build](https://github.com/lantasmatic/pash/actions/workflows/docs.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/docs.yml)

- **Secured** storage with Argon2id and XChaCha20-Poly1305 &mdash; Your password is safe behind the encryption.
- **CLI interface** password management experience &mdash; Ideal tool for geeks.
- **Multi-platform** support Windows/Linux/macOS &mdash; Use it anywhere you want.
- **Backup and sync** using Git for version control and sync, with changes from two devices merged entry by entry &mdash; Never lose contact with your password.

Checkout the source code on [GitHub](https://github.com/lantasmatic/pash/)!

## Installation

Install the latest stable portable release on **Linux or macOS** with `curl`, `tar`, and either `sha256sum` or `shasum`.

```sh
curl -fsSL https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.sh | sh
```

On **Windows**, run this in Windows PowerShell 5.1 or PowerShell 7.

```powershell
irm https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.ps1 | iex
```

Press Enter to install into `pash/` under the current directory, or enter `y` to choose a different folder.
The installer verifies the archive against the release's SHA-256 checksum and requires a new or empty folder.
Run `./pash/pash` or `.\pash\pash.exe` from the original directory. To run `pash` from anywhere,
follow the printed PATH instructions. The portable folder itself contains the executable.
The installer leaves your PATH unchanged.

For unattended installs, specify the exact destination. This skips the prompt and is required without a terminal.

```sh
curl -fsSL https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.sh | sh -s -- "$HOME/apps/pash"
```

```powershell
& ([scriptblock]::Create((irm https://raw.githubusercontent.com/lantasmatic/pash/main/scripts/install.ps1))) -InstallDir "$HOME\apps\pash"
```

You can also [download the portable archive](https://github.com/lantasmatic/pash/releases/latest) directly.
For a system-wide installation on Linux or macOS, [build from source](#build-from-source) with the `distrib` preset.
Windows supports only the portable layout.

### Updating pash

Run `pash update` from your system shell. It checks GitHub for the latest stable release,
shows the release notes, and asks before downloading an upgrade. Press Enter to decline.
You can check without installing with `pash update --check`, or skip the question with
`pash --yes update`. In the interactive pash shell, `update` only checks for releases.

Close other pash sessions before upgrading. Automatic installation requires a writable
official portable release with its original `pash-files.txt`, `curl`, and `tar` (on Windows,
use the system tar with ZIP support). Keep the entire release folder together. The updater
checks the signature and file hashes, replaces the bundled programs, plugins and documents,
and leaves your vault, settings and extra files in place. On Windows installation finishes
after pash exits. The next time you launch pash, it reports the result and removes the
temporary update files automatically.

For older releases, local builds and system installations, use the
[release page](https://github.com/lantasmatic/pash/releases/latest) or your original install
method. If your vault lives beside the executable, keep it when moving to a new folder.

**Interrupted installation.** After confirming all pash and updater processes have exited,
look for `.pash-update/journal` in the installation folder. If present, run
`./.pash-update/pash-updater --recover` (Windows PowerShell
`.\.pash-update\pash-updater.exe --recover`) from that folder to restore the previous release.
If the directory exists without a journal and no update is running, move it aside before retrying.

### Build from source

Before configuring CMake, run `git submodule update --init --recursive` from the repository root to fetch the pinned dependencies.

On Windows, pash supports only portable layout. By default it installs to `C:/Program Files/PassBash`, you will find the binary at `path/to/install/pash.exe`.

```bash
cmake --preset portable -G Ninja
cmake --build --preset portable --parallel
cmake --install build/portable --prefix path/to/install
```

On Linux/macOS, you follow the same portable install as Windows, or you can install it system-wide using the distrib preset. By default it installs to `/usr/local`, you will find the binary at `path/to/install/bin/pash`.

```bash
cmake --preset distrib
cmake --build --preset distrib --parallel
cmake --install build/distrib --prefix path/to/install
```

## Documentation

You can find the online document at [https://lantasmatic.github.io/pash](https://lantasmatic.github.io/pash). Currently you can only generate the documentation on Linux/macOS, and you need to install `doxygen` and `graphviz` first. Then you can generate the documentation using the following command:

```bash
cmake --preset docs
cmake --build --preset docs --parallel
```

You can find the generated documentation at `build/docs/html/`.
