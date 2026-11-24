/**
 * @file Hash.h
 * @brief Keyed hashing (BLAKE2b).
 */

#pragma once

#include "pash/algo/Key.h"

#include <array>
#include <cstddef>
#include <span>

namespace pash::algo
{

/**
 * @brief Size of a KeyedHash() digest, in bytes.
 */
inline constexpr std::size_t kHashSize = 32;

using Digest = std::array<std::byte, kHashSize>;

/**
 * @brief BLAKE2b-256 of `data`, keyed with `key` (RFC 7693, Monocypher's crypto_blake2b_keyed).
 * @details A keyed hash recognises data later without keeping it, and without giving anyone who lacks the key a
 * fingerprint to test guesses against. The shell uses it to check that the clipboard still holds what pash put
 * there (ARCHITECTURE.md §4.6).
 * @throws std::invalid_argument If the key is empty.
 */
[[nodiscard]] Digest KeyedHash(const Key& key, std::span<const std::byte> data);

} // namespace pash::algo
