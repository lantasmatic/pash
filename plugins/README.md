# extensions

All the extensions to PassBash. Each extension is a shared library following the PassBash plugin development guidelines.

Except shell built-in commands, all functionalities are implemented as extensions. The shell loads the extensions at runtime and provides a CLI interface to them.

| Plugin | Command |
|---|---|
| `ls` | `ls [PATH] [-l] [-1]`: list a group |
| `tree` | `tree [GROUP] [-L N] [-g]`: a group and everything under it |
| `find` | `find [GROUP] PATTERN [-r] [-a]`: search by name, and optionally in fields |
| `cat` | `cat [ENTRY] [FIELD...] [-s]`: show an entry |
| `touch` | `touch [-p] ENTRY...`: create entries |
| `mkdir` | `mkdir [-p] GROUP...`: create groups |
| `mv` | `mv SOURCE... DEST`: move or rename |
| `rm` | `rm [-r] [-f] PATH...`: remove |
| `echo` | `echo [-n] [TEXT...]`: print the arguments |
| `generate` | `generate [-l N] [-n N] [...]`: random passwords |
| `git` | `git ARGS...`: sync the encrypted vault (a skeleton for now) |

Each directory has its own `CMakeLists.txt`, and `-DPASH_PLUGINS="ls;cat"` builds only those. A plugin's tests live in
`tests/commands/Test<Plugin>.cpp`. See DEVELOPMENT.md, "Writing a Plugin".
