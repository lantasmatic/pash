# Bundled commands

Each subdirectory builds one loadable command. The shell provides built-ins such as `profile`, `clip` and `update`. Run `pash plugins` to check which modules loaded. Inside pash, type `help NAME` to see a command's options.

Use only `<pash/sdk/sdk.h>` for Pash includes. The [SDK](../pash/sdk/README.md) re-exports the component APIs used by commands. The `pash_add_plugin` helper links each module to `pash::sdk`.

| Plugin | Command |
|---|---|
| [`ls`](ls/README.md) | `ls [PATH] [-l] [-1]`: list a group |
| [`tree`](tree/README.md) | `tree [GROUP] [-L N] [-g]`: a group and everything under it |
| [`find`](find/README.md) | `find [GROUP] PATTERN [-r] [-a]`: search by name, and optionally in fields and notes |
| [`cat`](cat/README.md) | `cat [ENTRY] [FIELD...] [-s] [-n]`: show an entry, its fields or its note |
| [`edit`](edit/README.md) | `edit ENTRY [FIELD [VALUE]] [...]`: change fields and the note, one at a time or in a form |
| [`touch`](touch/README.md) | `touch [-p] ENTRY...`: create entries |
| [`mkdir`](mkdir/README.md) | `mkdir [-p] GROUP...`: create groups |
| [`mv`](mv/README.md) | `mv SOURCE... DEST`: move or rename |
| [`rm`](rm/README.md) | `rm [-r] [-f] PATH...`: remove |
| [`echo`](echo/README.md) | `echo [-n] [TEXT...]`: print the arguments |
| [`generate`](generate/README.md) | `generate [-l N] [-n N] [--set [ENTRY] FIELD] [...]`: random passwords, shown, copied or stored |
| [`git`](git/README.md) | `git init\|clone\|remote\|status\|log\|commit\|sync\|merge`: share the encrypted vault through a git remote, merging two devices' changes entry by entry |

Each directory has its own `CMakeLists.txt`, and `-DPASH_PLUGINS="ls;cat"` builds only those. A plugin's tests live in `tests/commands/Test<Plugin>.cpp`. A plugin's settings are `<plugin>.<name>` keys of `.pash.conf`, described in its help and by `config --keys`. Follow [Write and test a plugin](../docs/DEVELOPMENT.md#write-and-test-a-plugin) for a complete example.
