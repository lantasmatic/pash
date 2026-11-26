/**
 * @file Container.h
 * @brief The pash.db v1 container format (ARCHITECTURE.md §6.4). Private: VaultStore is its only user.
 * @details All integers are little-endian. The whole 88-byte header is the AEAD's associated data.
 *
 * | Offset | Size | Field                       |
 * |--------|------|-----------------------------|
 * | 0      | 8    | magic "PASHVLT\0"           |
 * | 8      | 2    | format version (1)          |
 * | 10     | 1    | KDF id (1 = Argon2id)       |
 * | 11     | 1    | AEAD id (1 = XChaCha20-Poly1305) |
 * | 12     | 4    | KDF memory (KiB)            |
 * | 16     | 4    | KDF passes                  |
 * | 20     | 4    | KDF lanes                   |
 * | 24     | 16   | salt                        |
 * | 40     | 16   | generation                  |
 * | 56     | 24   | nonce                       |
 * | 80     | 8    | payload length n            |
 * | 88     | n    | ciphertext                  |
 * | 88+n   | 16   | tag                         |
 */

#pragma once

#include "pash/core/Vault.h"
#include "pash/core/VaultStore.h"

#include <pash/algo/Aead.h>
#include <pash/algo/Key.h>
#include <pash/algo/SecureString.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace pash::core::detail
{

inline constexpr std::size_t kHeaderSize = 88;
inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::uint8_t kKdfArgon2id = 1;
inline constexpr std::uint8_t kAeadXChaCha20Poly1305 = 1;
inline constexpr std::size_t kMaxPayloadSize = std::size_t{ 256 } * 1024 * 1024;
inline constexpr std::size_t kMaxFileSize = kHeaderSize + kMaxPayloadSize + algo::kTagSize;
static_assert(kMaxFileSize == kMaxVaultFileSize, "VaultHeader.h states the same limit");

/**
 * @brief A parsed header plus what is needed to open the payload.
 */
struct ParsedContainer
{
    VaultHeader header;
    std::array<std::byte, algo::kNonceSize> nonce{};
    std::size_t payloadSize = 0;
};

/**
 * @brief Check and parse a whole pash.db file, before any allocation.
 * @throws FormatError For a bad magic number, version or algorithm id, out-of-range KDF parameters, or a size that does
 * not match the payload length.
 */
ParsedContainer ParseContainer(std::span<const std::byte> file);

/**
 * @brief A header with fresh random salt and generation.
 */
VaultHeader NewHeader(const algo::KdfParams& kdf);

/**
 * @brief Draw a new random generation.
 */
void NewGeneration(VaultHeader& header);

/**
 * @brief Check KDF parameters a user asked for.
 * @throws InvalidValue
 */
void ValidateUserKdf(const algo::KdfParams& kdf);

/**
 * @brief Argon2id of the password with the header's salt and parameters.
 * @throws FormatError If the header's parameters are invalid.
 */
algo::Key DeriveVaultKey(const algo::SecureString& password, const VaultHeader& header);

/**
 * @brief Encode and encrypt a vault under a header (with a fresh nonce) and key.
 * @throws InvalidOperation If the XML exceeds kMaxPayloadSize.
 */
std::vector<std::byte> SealContainer(const Vault& vault, const VaultHeader& header, const algo::Key& key);

/**
 * @brief Decrypt and decode a parsed file. The plaintext stays in secure memory.
 * @throws AuthError If the tag does not match. FormatError If the payload is not valid pash XML.
 */
Vault OpenContainer(std::span<const std::byte> file, const ParsedContainer& parsed, const algo::Key& key);

} // namespace pash::core::detail
