/**
 * @file Aead.h
 * @brief Authenticated encryption of the vault with XChaCha20-Poly1305.
 */

#pragma once

#include "pash/algo/Key.h"

#include <cstddef>
#include <span>

namespace pash::algo
{

/** @brief XChaCha20 nonce size. Random nonces of this size never collide in practice. */
inline constexpr std::size_t kNonceSize = 24;

/** @brief Poly1305 authentication tag size. */
inline constexpr std::size_t kTagSize = 16;

/**
 * @brief Encrypt and authenticate with XChaCha20-Poly1305.
 * @details The construction is RFC 8439's ChaCha20-Poly1305 with XChaCha20, which is the same as libsodium's
 * crypto_aead_xchacha20poly1305_ietf and draft-irtf-cfrg-xchacha.
 *
 * **Never seal two messages with the same key and nonce.** Use a fresh RandomBytes() nonce for every message.
 * @param cipher Receives the ciphertext. Must be as large as @p plain. It may be @p plain itself (in place), but must
 * not overlap it otherwise.
 * @param tag Receives the authentication tag.
 * @param key The key.
 * @param nonce A nonce never used with this key before.
 * @param ad Associated data: authenticated, not encrypted. May be empty.
 * @param plain The plaintext. May be empty.
 * @throws std::invalid_argument If the key is empty, or the buffers differ in size or overlap partially.
 */
void Seal(std::span<std::byte> cipher, std::span<std::byte, kTagSize> tag, const Key& key,
          std::span<const std::byte, kNonceSize> nonce, std::span<const std::byte> ad,
          std::span<const std::byte> plain);

/**
 * @brief Verify and decrypt what Seal() produced.
 * @details A wrong key, or any change to the ciphertext, tag, associated data or nonce, makes this return false. The
 * two cases cannot be told apart, by design.
 * @param plain Receives the plaintext, only if the tag verifies; otherwise it is left untouched. Must be as large as
 * @p cipher. It may be @p cipher itself (in place), but must not overlap it otherwise.
 * @param key The key.
 * @param nonce The nonce passed to Seal().
 * @param ad The associated data passed to Seal().
 * @param cipher The ciphertext.
 * @param tag The tag Seal() produced.
 * @return Whether the message is authentic.
 * @throws std::invalid_argument If the key is empty, or the buffers differ in size or overlap partially.
 */
[[nodiscard]] bool Open(std::span<std::byte> plain, const Key& key, std::span<const std::byte, kNonceSize> nonce,
                        std::span<const std::byte> ad, std::span<const std::byte> cipher,
                        std::span<const std::byte, kTagSize> tag);

} // namespace pash::algo
