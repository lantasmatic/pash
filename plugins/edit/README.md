# `edit` — Change an entry

Change an entry's fields and its note (alias `mod`). A field is named, or given by its position from 0, as `cat` shows it. A missing entry is created in an existing group. For passwords, leave the value off the command line and use the hidden prompts.

- `edit ENTRY FIELD VALUE [-s|-p]` sets a field: its value is replaced, or a new field is added at the end. A new field is marked sensitive when its name suggests it, unless `-s` or `-p` says otherwise.
- `edit ENTRY FIELD` asks for the value: hidden and twice for a sensitive field, otherwise starting from the old value. `--stdin` reads it from the next line of standard input instead. With `-s` or `-p`, an existing field is only marked.
- `edit ENTRY FIELD -d` deletes the field, `-r NAME` renames it in place, and `-m N` moves it to position N.
- `edit ENTRY -n [TEXT]` sets the note; `''` removes it. Without a text, it is edited on the terminal, or read whole from standard input with `--stdin`.

`edit ENTRY` alone opens a form on the terminal: the fields as `cat` shows them, then the note. Its keys, listed below it:

| Key | Does |
|---|---|
| `j` / `k`, the arrows, Home, End, PgUp, PgDn | select a field, or the note below them |
| `J` / `K`, Alt or Shift with the arrows | move the selected field down or up |
| `e`, Enter | edit the value (hidden for a sensitive one, and asked once: nothing is saved before `q`), or the note |
| `a`, `d` (Delete), `r` | add a field after the selection, delete it, rename it |
| `s`, `g`, `v` | mark it sensitive or not, generate a password into it, show its sensitive value |
| `n` | edit the note |
| `q` (Esc, Ctrl-D) | done: asks whether to save the changes |
| Ctrl-C | discard the changes, after asking |

Every change waits in a draft until `q` asks whether to save it, all at once. The vault stays locked for other pash processes while the form is open, and after `auto-lock` minutes without a key the form gives up, saves nothing, and the vault locks.

## Try it inside pash

```text
edit /work/github password
```

At the hidden prompts enter the new value twice. This updates the saved login only.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/edit/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestEdit.cpp) · [All plugins](../README.md)
