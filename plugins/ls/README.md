# `ls` — List a group

List the contents of a group: `ls [PATH] [-l] [-1]`. The first ten become the results `$0` to `$9`, which later commands in the interactive shell can use; there they are shown before each name.

## Try it inside pash

```text
ls -1 /work
```

Shows each child of the group on a separate line.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/ls/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestLs.cpp) · [All plugins](../README.md)
