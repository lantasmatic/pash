# Secrets and password generation

The cryptography behind the vault format. See [ARCHITECTURE.md §7](../../docs/ARCHITECTURE.md#7-algo-cryptography).

Include `<pash/algo/algo.h>` for the shared algo API. Plugins use `<pash/sdk/sdk.h>`.

| Header | Contents |
|---|---|
| `Kdf.h` | `DeriveKey`: Argon2id from the master password (default 64 MiB, 3 passes, 1 lane); `KdfParams` and `ValidateKdfParams` (at most 2 GiB, 10 passes, 64 lanes) |
| `Aead.h` | `Seal` / `Open`: XChaCha20-Poly1305 authenticated encryption (24-byte nonce, 16-byte tag) |
| `Key.h` | `Key`: the 32-byte vault key |
| `SecureBuffer.h` | `SecureBuffer`: fixed-size buffer for secrets, in pages locked when possible, wiped on destruction |
| `SecureString.h` | `SecureString`: growable password text in a `SecureBuffer` |
| `Password.h` | `GeneratePassword` returns a `SecureString` using a `PasswordPolicy` |
| `Hash.h` | `KeyedHash` identifies copied text for clipboard cleanup |
| `Random.h` | `RandomBytes`: the operating system's CSPRNG |
| `Wipe.h` | `SecureWipe`: erasing memory the compiler cannot skip |

Rules:

- Only standard exceptions are thrown: `std::invalid_argument`, `std::bad_alloc`, and `std::system_error` from the random source.
- There is no state, and secure memory comes from the operating system rather than the C++ heap, so algo can be linked into more than one binary. Core's API uses algo types, so every binary that uses them links its own copy: algo must never gain a pool, a cache or any other global.
- Monocypher (vendored) provides the primitives and stays a private dependency.
- PassBashPro's MD5 and XTEA are not supported. Core can read legacy plaintext XML. The proposed `import-legacy` command is not available.

## Explore

Use `algo::GeneratePassword(policy)` and keep the returned secure string alive while using its view.

[Public headers](https://github.com/lantasmatic/pash/tree/main/pash/algo/include/pash/algo) · [Tests](https://github.com/lantasmatic/pash/tree/main/tests/algo) · [Developer guide](../../docs/DEVELOPMENT.md)
