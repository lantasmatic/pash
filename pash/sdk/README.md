# Plugin SDK

Start with the [tested hello plugin](../../docs/DEVELOPMENT.md#write-and-test-a-plugin). Include `<pash/sdk/sdk.h>` and link to `pash::sdk`.

The SDK contains the plugin and command interfaces, argument specs (`ArgSpec`) and parsed arguments (`Arguments`), access levels, error types, the version handshake, and helpers shared by several plugins. It re-exports the `core` and `console` types that commands work with.

The SDK has no argument parser of its own and does not depend on CLI11: a command declares its arguments as plain data, and the shell parses command lines against that declaration (see [ARCHITECTURE.md §9.9](../../docs/ARCHITECTURE.md#99-argument-specs-and-completion)).

See [ARCHITECTURE.md §9](../../docs/ARCHITECTURE.md#9-plugin-system) for the binary-boundary rules and [§9.10](../../docs/ARCHITECTURE.md#910-writing-a-plugin) for a plugin walkthrough.

## Explore

Compare `plugins/echo` for argument parsing with `plugins/ls` for read access.

[Public headers](https://github.com/lantasmatic/pash/tree/main/pash/sdk/include/pash/sdk) · [Tests](https://github.com/lantasmatic/pash/tree/main/tests/sdk) · [Developer guide](../../docs/DEVELOPMENT.md)
