# Contributing to PassBash

👋 A clearer example, a reproducible bug report or a small regression test can make someone's first five minutes with pash much easier.

## Pick a starting point

| You want to…                   | Start here                                                                                         |
| ------------------------------ | -------------------------------------------------------------------------------------------------- |
| 📝 Improve the instructions    | Follow the [user guide](docs/USER_GUIDE.md) with a practice profile. Describe where you got stuck. |
| 💻 Work on a command           | Compare `plugins/echo/plugin.cpp` with `tests/commands/TestEcho.cpp`.                              |
| 🧩 Build a new plugin          | Follow the [developer guide](docs/DEVELOPMENT.md) from setup through the tested `hello` example.   |
| ⚙️ Change the shell or storage | Read the [architecture](docs/ARCHITECTURE.md) and the tests for the component first.               |

For a large change, consider discussing the problem and expected behavior in [an issue](https://github.com/lantasmatic/pash/issues) before writing code.

## Report a problem or suggest a feature

Run `pash issue` for a short guide. Search [existing issues](https://github.com/lantasmatic/pash/issues) before opening a new one.

- [Report a bug](https://github.com/lantasmatic/pash/issues/new?template=bug_report.yml) with your OS, terminal, installation method, `pash --version`, steps to reproduce, expected result and what happened instead.
- [Suggest a feature](https://github.com/lantasmatic/pash/issues/new?template=feature_request.yml) by describing your goal and how pash could help. An example command and its expected output are helpful.

To reproduce a bug with made-up data, open a terminal in an empty folder and run `pash --config ./test.conf --home ./test-data`. Keep both options on every launch so the test uses its own settings and vault.

Before posting, remove private names, paths and remote URLs from output. Never attach real passwords, vault files, backups, signing keys or unedited terminal recordings. Keep sensitive vulnerability details out of public issues.

## Send a pull request

1. Fork [lantasmatic/pash](https://github.com/lantasmatic/pash) on GitHub. Clone your fork with its submodules and create a topic branch. Replace `YOUR-NAME` with your GitHub username.

   ```sh
   git clone --recurse-submodules https://github.com/YOUR-NAME/pash.git
   cd pash
   git switch -c improve-first-run
   ```

2. Make one focused change. Follow the [developer guide](docs/DEVELOPMENT.md) for prerequisites, tests and formatting. For prose changes, check the links and render the affected pages. A typo fix doesn't need a C++ build.
3. Check `git status --short` and `git diff --check`. Stage only the intended files. For example, for a user guide change:

   ```sh
   git add docs/USER_GUIDE.md
   git diff --cached
   git commit -m "Explain the first unlock prompt"
   git push -u origin HEAD
   ```

4. Open a pull request against `lantasmatic/pash` on `main`. Describe the problem, the change and how someone else can verify it. List the systems and commands you tested and any gaps. Respond to review by pushing further commits to the same branch.

Keep your PR in draft while you work. Mark it ready for review to start CI. Each new push cancels the previous run and checks the entire PR. Converting the PR back to draft stops the current run.

CI skips builds and sanitizers only when all changes are confined to `README.md`, `CONTRIBUTING.md`, Markdown or CSS files under `docs/` and `docs/Doxyfile.in`. Changes to either Windows executable icon (`assets/favicon.ico` or `assets/favicon-updater.ico`) trigger builds.

### Before requesting review

- [ ] The example or test reproduces the behavior, including relevant errors.
- [ ] Help, guides and public API comments agree with the change.
- [ ] Changed C++ files follow `.clang-format`. Relevant tests pass.
- [ ] The diff contains no secrets, build outputs or accidental submodule changes.
- [ ] Installer changes have been tested with the offline fixtures.
