# extensions - cat

Show an entry: `cat [ENTRY] [FIELD...] [-s] [-n]`. The fields come first, sensitive values masked unless `--show`, then the note. On a terminal each field shows its position, counting from 0, which addresses it like its name does: `cat github 1`. With fields, only their values are printed, one per line, for scripts; `--note` prints only the note.

Setting (pash.conf, change it with `config`): `cat.results = true` makes `cat ENTRY` in the interactive shell keep the first ten values as `$0` to `$9`, sensitive ones too, so `clip -r 1` copies the second. It is off by default.
