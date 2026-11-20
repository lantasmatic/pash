# algo

Encryption and hashing algorithms used by PassBash. See [ARCHITECTURE.md §7](../../ARCHITECTURE.md#7-algo-cryptography).

- Argon2id: derives the key from the master password (via Monocypher)
- XChaCha20-Poly1305: authenticated encryption of the vault (via Monocypher)
- OS CSPRNG, secure wipe, `SecureBuffer`
- MD5 and XTEA: **legacy only**, used to import PassBashPro vaults
