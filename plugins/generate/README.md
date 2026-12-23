# `generate` — Generate a password

The default is 20 characters. Choose a length with `-l`, a count with `-n`, or exclude look-alikes with `--no-ambiguous`. Run `help generate` for all character options.

By default, generated passwords appear on screen. The interactive shell remembers up to ten as `$0` through `$9`. Use `clip $0` to copy the first one and `flush` to forget them. Use `--copy` to copy a single password without displaying it or `--set ENTRY FIELD` to save it.

## Try it inside pash

```text
generate --set /work/forum password
```

Stores a new sensitive value without displaying it. The group must exist. A previous value in that field is replaced.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/generate/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestGenerate.cpp) · [All plugins](../README.md)
