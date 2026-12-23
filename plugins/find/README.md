# `find` — Search the vault

Search for groups and entries by name, in any case: `find [GROUP] PATTERN [-r] [-a]`. `-r` takes a regular expression; `-a` also searches field names, values that are not sensitive, and notes. The first ten become the results `$0` to `$9`, like those of `ls`.

## Try it inside pash

```text
find /work github
```

Looks for matching names under `/work`. Use `cat $0` if the first result is the entry you want.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/find/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestFind.cpp) · [All plugins](../README.md)
