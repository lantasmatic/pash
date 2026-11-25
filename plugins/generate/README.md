# extensions - generate

Generate random passwords from the operating system's random source: `generate [-l N] [-n N] [--no-upper]
[--no-lower] [--no-digits] [--no-symbols] [--no-ambiguous] [-c] [--set [ENTRY] FIELD]`. In the interactive shell, the
first ten become the results `$0` to `$9`: `clip -r N` copies one, and `flush` forgets them. With `--copy`, the
password goes to the clipboard and is never shown. With `--set`, it is stored in a field instead, marked sensitive;
a missing entry is created.
