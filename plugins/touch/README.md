# `touch` — Create empty entries

Create entries: `touch [-p] ENTRY...`. An entry that exists stays as it is; `-p` also creates the groups above it.

## Try it inside pash

```text
touch -p /work/github
```

Creates the group if needed. Use `edit /work/github` to fill in the entry.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/touch/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestTouch.cpp) · [All plugins](../README.md)
