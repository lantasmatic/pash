/**
 * @file Kdf.h
 * @brief Deriving the vault key from the master password with Argon2id.
 */

#pragma once

#include "pash/algo/Key.h"
#include "pash/algo/SecureString.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace pash::algo
{

/** @brief The salt size pash uses: 16 random bytes, new on every password change (RFC 9106 §3.1). */
inline constexpr std::size_t kSaltSize = 16;

/** @brief The shortest salt Argon2 accepts (RFC 9106 §3.1). */
inline constexpr std::size_t kMinSaltSize = 8;

/**
 * @name Sanity limits
 * @brief Upper bounds on what a vault header may ask for.
 * @details Headers are read from files that may be damaged or crafted (one pulled through git, say), so parameters are
 * checked before any memory is allocated. The limits allow RFC 9106's first recommended option (2 GiB, 1 pass) and
 * settings far stronger than the defaults, while capping what a crafted header can demand: at most 2 GiB and about
 * 15 seconds of derivation on a current machine.
 * @{
 */
inline constexpr std::uint32_t kMaxKdfMemoryKiB = 2u * 1024 * 1024; // 2 GiB
inline constexpr std::uint32_t kMaxKdfPasses = 10;
inline constexpr std::uint32_t kMaxKdfLanes = 64;

/** @} */

/**
 * @brief Argon2id cost parameters, stored in every vault header.
 * @details The defaults (64 MiB, 3 passes, 1 lane) follow RFC 9106's second recommended option, with one lane
 * because Monocypher computes lanes one after another anyway.
 * @ingroup algo_api
 */
struct KdfParams
{
    std::uint32_t memoryKiB = 65536; ///< memory cost in KiB, at least 8 per lane
    std::uint32_t passes = 3;        ///< time cost, at least 1
    std::uint32_t lanes = 1;         ///< parallelism, at least 1

    friend bool operator==(const KdfParams&, const KdfParams&) = default;
};

/**
 * @brief Check Argon2id parameters against Argon2's rules and the sanity limits above.
 * @throws std::invalid_argument With a message naming the offending parameter.
 */
void ValidateKdfParams(const KdfParams& params);

/**
 * @brief Derive a vault key from a password with Argon2id (version 0x13, no secret, no associated data).
 * @details Takes as long and as much memory as the parameters say: about half a second and 64 MiB with the defaults.
 * The work area is locked into RAM on a best-effort basis and wiped by Monocypher before it is released.
 * @param password The master password, as UTF-8.
 * @param salt The salt, normally kSaltSize random bytes. At least kMinSaltSize bytes.
 * @param params The cost parameters. There is no default: callers pass what the vault header says.
 * @throws std::invalid_argument If the parameters are invalid, the salt is too short, or the password or salt is
 * larger than 4 GiB.
 * @throws std::bad_alloc If the work area cannot be mapped.
 */
[[nodiscard]] Key DeriveKey(const SecureString& password, std::span<const std::byte> salt, const KdfParams& params);

} // namespace pash::algo
