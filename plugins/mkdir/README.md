# `mkdir` — Create groups

Create groups: `mkdir [-p] GROUP...`. `-p` also creates the groups above them, and accepts groups that exist.

## Try it inside pash

```text
mkdir -p /work/team
```

Creates missing groups along the path.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/mkdir/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestMkdir.cpp) · [All plugins](../README.md)
