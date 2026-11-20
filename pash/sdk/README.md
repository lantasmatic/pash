# sdk

The plugin SDK of PassBash: the only API plugins see.

It contains the plugin and command interfaces, access levels, error types, the version
handshake, and helpers shared by several plugins. It re-exports the `core` and `console`
types that commands work with.

See [ARCHITECTURE.md §9](../../ARCHITECTURE.md#9-plugin-system) for the binary-boundary
rules and [§9.10](../../ARCHITECTURE.md#910-writing-a-plugin) for a plugin walkthrough.
