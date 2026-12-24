# Plugin SDK

Start with the [tested hello plugin](../../docs/DEVELOPMENT.md#write-and-test-a-plugin). Include `<pash/sdk/sdk.h>` and link to `pash::sdk`.

The SDK contains the plugin and command interfaces, argument specs (`ArgSpec`) and parsed arguments (`Arguments`), access levels, error types, the version handshake, and helpers shared by several plugins.

Use `<pash/sdk/sdk.h>` as the only Pash include in plugin sources and headers. It includes the component headers `algo.h`, `console.h` and `core.h`, keeping the APIs in their original namespaces.

- [`core`](../core/README.md) provides the vault model, validation, codecs, transactions and three-way merging. The shell owns vault storage and locking.
- [`console`](../console/README.md) provides styled output, text escaping, tables, trees, prompts, editors, forms and terminal access.
- [`algo`](../algo/README.md) provides cryptographic primitives, password generation, secure buffers and memory wiping.

The SDK has no argument parser of its own and does not depend on CLI11: a command declares its arguments as plain data, and the shell parses command lines against that declaration (see [ARCHITECTURE.md §9.9](../../docs/ARCHITECTURE.md#99-argument-specs-and-completion)).

See [ARCHITECTURE.md §9](../../docs/ARCHITECTURE.md#9-plugin-system) for the binary-boundary rules and [§9.10](../../docs/ARCHITECTURE.md#910-writing-a-plugin) for a plugin walkthrough.

## Explore

Compare `plugins/echo` for argument parsing with `plugins/ls` for read access.

[Public headers](https://github.com/lantasmatic/pash/tree/main/pash/sdk/include/pash/sdk) · [Tests](https://github.com/lantasmatic/pash/tree/main/tests/sdk) · [Developer guide](../../docs/DEVELOPMENT.md)
