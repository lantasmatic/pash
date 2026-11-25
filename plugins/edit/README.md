# extensions - edit

Change an entry's fields and its note (alias `mod`). A field is named, or given by its position from 0, as `cat` shows it. A missing entry is created, in a group that exists.

- `edit ENTRY FIELD VALUE [-s|-p]` sets a field: its value is replaced, or a new field is added at the end. A new field is marked sensitive when its name suggests it, unless `-s` or `-p` says otherwise.
- `edit ENTRY FIELD` asks for the value: hidden and twice for a sensitive field, otherwise starting from the old value. `--stdin` reads it from the next line of standard input instead. With `-s` or `-p`, an existing field is only marked.
- `edit ENTRY FIELD -d` deletes the field, `-r NAME` renames it in place, and `-m N` moves it to position N.
- `edit ENTRY -n [TEXT]` sets the note; `''` removes it. Without a text, it is edited on the terminal, or read whole from standard input with `--stdin`.
