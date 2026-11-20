#include "pash/algo/Kdf.h"

#include "Internal.h"

#include <monocypher.h>

#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace pash::algo
{

namespace
{

void Reject(const std::string& what, std::uint32_t low, std::uint32_t high, std::uint32_t got)
{
    throw std::invalid_argument("unsupported Argon2 parameters: " + what + " must be between " + std::to_string(low) +
                                " and " + std::to_string(high) + ", got " + std::to_string(got));
}

} // namespace

void ValidateKdfParams(const KdfParams& params)
{
    // Lanes first: the memory minimum depends on them.
    if (params.lanes < 1 || params.lanes > kMaxKdfLanes)
    {
        Reject("lanes", 1, kMaxKdfLanes, params.lanes);
    }
    if (params.passes < 1 || params.passes > kMaxKdfPasses)
    {
        Reject("passes", 1, kMaxKdfPasses, params.passes);
    }
    // Argon2 needs at least 8 KiB per lane (RFC 9106 §3.1).
    const std::uint32_t minimumMemory = 8 * params.lanes;
    if (params.memoryKiB < minimumMemory || params.memoryKiB > kMaxKdfMemoryKiB)
    {
        Reject("memory (KiB)", minimumMemory, kMaxKdfMemoryKiB, params.memoryKiB);
    }
}

Key DeriveKey(const SecureString& password, std::span<const std::byte> salt, const KdfParams& params)
{
    ValidateKdfParams(params);
    constexpr std::size_t kMaxInput = std::numeric_limits<std::uint32_t>::max();
    if (salt.size() < kMinSaltSize)
    {
        throw std::invalid_argument("the Argon2 salt must be at least " + std::to_string(kMinSaltSize) + " bytes");
    }
    if (salt.size() > kMaxInput || password.Size() > kMaxInput)
    {
        throw std::invalid_argument("the password or salt is too long for Argon2");
    }
    if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t))
    {
        // 32-bit builds: kMaxKdfMemoryKiB bytes do not fit in a size_t.
        if (params.memoryKiB > std::numeric_limits<std::size_t>::max() / 1024)
        {
            throw std::bad_alloc();
        }
    }

    // Monocypher needs nb_blocks * 1024 bytes aligned for uint64_t; pages are. It wipes the area when it is done.
    const detail::Pages workArea(static_cast<std::size_t>(params.memoryKiB) * 1024);
    SecureBuffer hash(Key::kSize);

    // Monocypher hashes the password even when it is empty, so give it a valid pointer.
    static constexpr std::uint8_t kNothing = 0;
    const crypto_argon2_config config{
        .algorithm = CRYPTO_ARGON2_ID,
        .nb_blocks = params.memoryKiB,
        .nb_passes = params.passes,
        .nb_lanes = params.lanes,
    };
    const crypto_argon2_inputs inputs{
        .pass = password.Empty() ? &kNothing : detail::U8(password.Bytes().data()),
        .salt = detail::U8(salt.data()),
        .pass_size = static_cast<std::uint32_t>(password.Size()),
        .salt_size = static_cast<std::uint32_t>(salt.size()),
    };
    crypto_argon2(detail::U8(hash.Data()), static_cast<std::uint32_t>(Key::kSize), workArea.Data(), config, inputs,
                  crypto_argon2_no_extras);

    return detail::KeyAccess::Make(std::move(hash));
}

} // namespace pash::algo
