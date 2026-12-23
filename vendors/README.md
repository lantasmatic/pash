# vendors

PassBash tracks its third-party libraries as Git submodules. From the repository root, run `git submodule update --init --recursive` after cloning or changing dependency revisions.

The shell uses [nlohmann/json v3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0) for release metadata. The shell and standalone updater use [PicoSHA2 v1.0.1](https://github.com/okdshin/PicoSHA2/tree/v1.0.1) for checksums. Both are MIT licensed.
