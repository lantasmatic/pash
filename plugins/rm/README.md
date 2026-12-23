# `rm` — Remove an item

Remove groups and entries: `rm [-r] [-f] PATH...` (alias `remove`). It asks first, unless `-f`; a group needs `-r`; the root group is never removed.

## Try it inside pash

```text
rm /practice/unused
```

Check the path at the confirmation prompt. Decline to keep the item.

[Implementation](https://github.com/lantasmatic/pash/blob/main/plugins/rm/plugin.cpp) · [Tests](https://github.com/lantasmatic/pash/blob/main/tests/commands/TestRm.cpp) · [All plugins](../README.md)
