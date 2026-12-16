# shell

PassBash shell is the CLI interface for PassBash.

On top of the core library, the shell provides a CLI interface with user management, and coordinates all extension
commands:

- the global options, the data home and `pash.conf`, with the plugins' settings kept as written;
- profiles, the session and the unlock chain: the master password is asked for only when a command needs the vault;
- the dispatcher, which runs every command line through the same pipeline of parsing, access checks, locks,
  transactions and saving;
- the interactive shell: line editing, history, tab completion, the results `$0` to `$9`, shell variables, auto-lock
  and nested shells;
- the clipboard, cleared after a while by a detached helper, and standard input for commands' `--stdin`;
- other programs run for commands (`git`), never through a shell and in the foreground, so Ctrl-C stops the program
  but not pash, and new profiles put together out of sight (`git clone`), published once they hold a vault;
- the plugin manager, and the built-in commands in `src/builtins/`: `help`, `version`, `plugins`, `config`,
  `profile`, `passwd`, `cd`, `pwd`, `clip`, `set`, `unset`, `flush`, `exit`, `clear`, `history`, `lock` and
  `unlock`.

See [ARCHITECTURE.md §4, §5 and §10](../../docs/ARCHITECTURE.md).
