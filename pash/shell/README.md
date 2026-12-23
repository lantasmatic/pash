# Command shell

The shell runs one-shot commands and interactive sessions. Trace startup in `src/Shell.cpp`, then follow a command through `src/Dispatcher.cpp`.

## Responsibilities

- **Startup** parses global options and reads `~/.pash.conf`, including plugin settings, before resolving the data home. The plugin manager discovers and registers commands.
- **Profiles and sessions** determine which vault to use and when to prompt for the master password. The interactive shell provides history, completion, results (`$0` through `$9`), variables, nested shells and automatic locking.
- **Dispatch** parses arguments, checks access, takes locks and coordinates transactions and saves. Built-ins and plugins use the same dispatcher.
- **Services** handle clipboard clearing, standard input, foreground programs such as Git and unpublished profiles during `git clone`.
- **Updates** run through `src/update/` and the standalone helper in `updater/`.

Built-ins live in `src/builtins/`. Run `pash --no-plugins help` to see the public commands available without external modules. For the design, see the [architecture guide](../../docs/ARCHITECTURE.md), sections 4, 5 and 10.

## Explore

Compare `pash help generate` with `pash generate --set /work/demo password` to trace a command that requests write access only for some arguments. Use the scratch profile from the developer guide and create `/work` first.

[Shell sources](https://github.com/lantasmatic/pash/tree/main/pash/shell/src) · [Tests](https://github.com/lantasmatic/pash/tree/main/tests/shell) · [Developer guide](../../docs/DEVELOPMENT.md)
