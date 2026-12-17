# PassBash Renovated

> PassBash (pash) is a light-weight cross-platform command-line password manager.

[![CI](https://github.com/lantasmatic/pash/actions/workflows/ci.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/ci.yml)
[![Release](https://github.com/lantasmatic/pash/actions/workflows/release.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/release.yml)
[![Docs](https://github.com/lantasmatic/pash/actions/workflows/docs.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/docs.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)

[![CI](https://github.com/lantasmatic/pash/actions/workflows/ci.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/ci.yml)
[![Release](https://github.com/lantasmatic/pash/actions/workflows/release.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/release.yml)
[![Docs](https://github.com/lantasmatic/pash/actions/workflows/docs.yml/badge.svg)](https://github.com/lantasmatic/pash/actions/workflows/docs.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)

- **Secured** storage with Argon2id and XChaCha20-Poly1305 &mdash; Your password is safe behind the encryption.
- **CLI interface** password management experience &mdash; Ideal tool for geeks.
- **Multi-platform** support Windows/Linux/macOS &mdash; Use it anywhere you want.
- **Backup and sync** using Git for version control and sync, with changes from two devices merged entry by entry &mdash; Never lose contact with your password.

## Installation

You can get the portable binary from the [release page](https://github.com/lantasmatic/pash/releases/latest) or build it from source.

### Build from source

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
