# core

The vault model and its storage. See [ARCHITECTURE.md §6](../../docs/ARCHITECTURE.md#6-core-data-model-and-storage).

| Header | Contents |
|---|---|
| `Vault.h` | `Vault`: the tree, viewed through const references and changed only through its methods; `Walk` |
| `Node.h` | `Node`, `Group`, `Entry`, `Field`: read-only views |
| `VaultPath.h` | `VaultPath`: normalised paths, `Parse` relative to a cwd |
| `Names.h` | Name and value rules, `IsValidUtf8`, `GuessSensitive`, `kMaxDepth` |
| `Transaction.h` | `Transaction`: snapshot, commit, rollback |
| `Codec.h` | `EncodeXml` / `DecodeXml`: pash's plain XML, with its own strict reader |
| `VaultStore.h` | `VaultStore`, `UnlockedVault`, `VaultHeader`: one vault directory (shell only) |
| `FileLock.h` | `FileLock`: advisory locks (shell only) |
| `Files.h` | `ReadFile`, `WriteFileAtomically` |
| `Legacy.h` | `legacy::ParsePlainXml` / `LoadPlainXml`: PassBashPro's `order 66` dump |
| `Error.h` | `core::Error` and its subclasses |

Rules:

- Core knows nothing about users, profiles, the shell or terminals. The shell builds profiles
  from `VaultStore`: one directory per profile.
- Every change to vault data is a `Vault` method, addressed by path and field selector. It
  validates first, changes nothing when it throws, and raises `Revision()` only for real changes.
- Every vault the model accepts can be saved and opened again: names and values are restricted
  to what the format represents losslessly.
- Field values are wiped on a best-effort basis; the decrypted payload never leaves secure
  memory before it is parsed.
- Every error is a `core::Error`, exported with a key function, so it can be caught by type in
  any binary.
- algo is a public dependency, because the API takes `algo::SecureString` and
  `algo::KdfParams`. tinyxml2 is private and used only for the PassBashPro dump.
- Platform code lives in `src/posix/` and `src/windows/`. Every platform compiles both, and each
  file guards its contents with `PASH_PLATFORM_POSIX` or `PASH_PLATFORM_WINDOWS` (defined by the
  top-level `CMakeLists.txt`).
- Nothing is thread-safe.
