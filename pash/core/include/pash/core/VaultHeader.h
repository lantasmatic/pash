/**
 * @file VaultHeader.h
 * @brief What a pash.db file says about itself without its password (ARCHITECTURE.md §6.4).
 * @details Separate from VaultStore.h, which is for the shell only, because a plugin may check a vault file it holds in
 * memory, such as a version of it in git.
 */

#pragma once

#include "pash/core/Export.h"

#include <pash/algo/Kdf.h>

#include <array>
#include <cstddef>
#include <span>

namespace pash::core
{

/**
 * @brief The plaintext, authenticated part of a pash.db header that callers care about.
 */
struct VaultHeader
{
    algo::KdfParams kdf;                           ///< Argon2id cost; raised with `profile passwd --rehash`
    std::array<std::byte, algo::kSaltSize> salt{}; ///< new on every password change
    std::array<std::byte, 16> generation{};        ///< new on every save; detects changes by others

    friend bool operator==(const VaultHeader&, const VaultHeader&) = default;
};

/// The largest pash.db there can be: an 88-byte header, at most 256 MiB of encrypted payload and a 16-byte tag.
inline constexpr std::size_t kMaxVaultFileSize = 88 + std::size_t{ 256 } * 1024 * 1024 + 16;

/**
 * @brief Check a whole pash.db held in memory and read its header, without a password: its magic number, version,
 * algorithms, KDF limits and exact size. That it decrypts is not checked; that needs the password.
 * @throws FormatError If it is not a pash vault, or one this version cannot read.
 */
PASH_CORE_API VaultHeader ReadVaultHeader(std::span<const std::byte> file);

} // namespace pash::core
