# `tree` — Explore nested groups

Show a group and everything under it: `tree [GROUP] [-L N] [-g]`.

## Try it inside pash

```text
tree /work -L 2
```

Limits the display to two levels below the starting group.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/tree/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestTree.cpp) · [All plugins](../README.md)
