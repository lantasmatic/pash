# `cat` — Inspect an entry

Show an entry: `cat [ENTRY] [FIELD...] [-s] [-n]`. The fields come first, sensitive values masked unless `--show`, then the note. On a terminal each field shows its position, counting from 0, which addresses it like its name does: `cat github 1`. With fields, only their values are printed, one per line, for scripts; `--note` prints only the note.

In the interactive shell, enable `cat.results` to copy a multiline note, including any trailing newline.

```text
config cat.results true
cat my-key
clip $9
```

With this setting on, `cat ENTRY` keeps the first nine fields as `$0` through `$8`, including masked values. Both `cat ENTRY` and `cat -n ENTRY` keep the original note in `$9` and clear that slot if the entry has no note. Selecting individual fields leaves all results unchanged. The setting is off by default.

Notes are displayed in full and searchable with `find -a`. Use `flush` to forget the results and `clip --clear` to clear the clipboard.

## Try it inside pash

```text
cat /work/github
```

Displays the login with sensitive values masked.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/cat/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestCat.cpp) · [All plugins](../README.md)
