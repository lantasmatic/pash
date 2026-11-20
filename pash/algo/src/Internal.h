/**
 * @file Internal.h
 * @brief Helpers shared by algo's sources. Not installed, not visible to other components.
 */

#pragma once

#include "pash/algo/Key.h"
#include "pash/algo/SecureBuffer.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace pash::algo::detail
{

/** @brief Monocypher speaks uint8_t; algo's API speaks std::byte. The casts live only here. */
inline std::uint8_t* U8(std::byte* bytes) noexcept
{
    return reinterpret_cast<std::uint8_t*>(bytes);
}

inline const std::uint8_t* U8(const std::byte* bytes) noexcept
{
    return reinterpret_cast<const std::uint8_t*>(bytes);
}

/**
 * @brief Round a size up to whole pages.
 * @throws std::bad_alloc If the result does not fit in a size_t.
 */
std::size_t RoundUpToPages(std::size_t bytes, std::size_t pageSize);

/** @brief Equal size and content, in time that depends only on the size. */
bool ConstantTimeEqual(std::span<const std::byte> lhs, std::span<const std::byte> rhs) noexcept;

/** @brief Whether two ranges share some bytes without being the same range. Exact aliasing is fine for Monocypher. */
bool OverlapPartially(std::span<const std::byte> lhs, std::span<const std::byte> rhs) noexcept;

/** @brief Lets DeriveKey() build a Key without making the constructor public. */
struct KeyAccess
{
    static Key Make(SecureBuffer bytes) noexcept
    {
        return Key(std::move(bytes));
    }
};

} // namespace pash::algo::detail
