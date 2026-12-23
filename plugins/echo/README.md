# `echo` — Print text

Print the arguments, after the shell expanded `$N` and `$NAME` in them: `echo [TEXT...]`.

## Try it inside pash

```text
echo "two words"
```

Prints the text followed by a newline. Use `-n` to omit the newline.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/echo/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestEcho.cpp) · [All plugins](../README.md)
