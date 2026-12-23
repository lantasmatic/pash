# `mv` — Move or rename items

Move or rename groups and entries: `mv SOURCE... DEST` (aliases `move` and `rename`). Into a group that exists, the names stay; one source and a new path move and rename at once. `mv` never replaces anything.

## Try it inside pash

```text
mv /work/github /work/github-old
```

Renames the entry when the destination is unused.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/mv/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestMv.cpp) · [All plugins](../README.md)
