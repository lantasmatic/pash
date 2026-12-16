# extensions

All the extensions to PassBash. Each extension is a shared library following the PassBash plugin development guidelines.

Except shell built-in commands, all functionalities are implemented as extensions. The shell loads the extensions at runtime and provides a CLI interface to them.

| Plugin | Command |
|---|---|
| `ls` | `ls [PATH] [-l] [-1]`: list a group |
| `tree` | `tree [GROUP] [-L N] [-g]`: a group and everything under it |
| `find` | `find [GROUP] PATTERN [-r] [-a]`: search by name, and optionally in fields and notes |
| `cat` | `cat [ENTRY] [FIELD...] [-s] [-n]`: show an entry, its fields or its note |
| `edit` | `edit ENTRY [FIELD [VALUE]] [...]`: change fields and the note, one at a time or in a form |
| `touch` | `touch [-p] ENTRY...`: create entries |
| `mkdir` | `mkdir [-p] GROUP...`: create groups |
| `mv` | `mv SOURCE... DEST`: move or rename |
| `rm` | `rm [-r] [-f] PATH...`: remove |
| `echo` | `echo [-n] [TEXT...]`: print the arguments |
| `generate` | `generate [-l N] [-n N] [--set [ENTRY] FIELD] [...]`: random passwords, shown, copied or stored |
| `git` | `git init\|clone\|remote\|status\|log\|commit\|sync\|merge`: share the encrypted vault through a git remote, merging two devices' changes entry by entry |

Each directory has its own `CMakeLists.txt`, and `-DPASH_PLUGINS="ls;cat"` builds only those. A plugin's tests live in
`tests/commands/Test<Plugin>.cpp`. A plugin's settings are `<plugin>.<name>` keys of `pash.conf`, described in its
help and by `config --keys`. See [DEVELOPMENT.md](../docs/DEVELOPMENT.md), "Writing a Plugin".
