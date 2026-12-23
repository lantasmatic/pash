/**
 * @file Key.h
 * @brief The 256-bit symmetric key that encrypts a vault.
 */

#pragma once

#include "pash/algo/SecureBuffer.h"

#include <cstddef>
#include <span>

namespace pash::algo
{

namespace detail
{
struct KeyAccess;
}

/**
 * @brief Exactly 32 secret bytes in a SecureBuffer: a vault key.
 * @details
 * - Real keys come from DeriveKey(). Random() and FromBytes() exist for tests and future key types.
 * - Move-only; copies are explicit, with Clone().
 * - A default-constructed or moved-from key is empty. Bytes(), Seal() and Open() reject an empty key.
 * @ingroup algo_api
 */
class Key
{
public:
    static constexpr std::size_t kSize = 32;

    /** @brief An empty key. */
    Key() noexcept = default;

    /**
     * @brief A fresh random key from the operating system's random source.
     * @throws std::system_error If the random source fails.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    [[nodiscard]] static Key Random();

    /**
     * @brief A key holding a copy of some bytes, for known-answer tests. Wiping the source is the caller's job.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    [[nodiscard]] static Key FromBytes(std::span<const std::byte, kSize> bytes);

    Key(Key&& other) noexcept = default;
    Key& operator=(Key&& other) noexcept = default;
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    ~Key() = default;

    /**
     * @brief An independent copy. The copy of an empty key is empty.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    [[nodiscard]] Key Clone() const;

    /// @brief True for a default-constructed or moved-from key. Check before calling Bytes().
    bool Empty() const noexcept
    {
        return _bytes.Empty();
    }

    /**
     * @brief Borrow the key material for the lifetime of the underlying buffer. Keep it out of diagnostics.
     * @throws std::invalid_argument If the key is empty.
     */
    std::span<const std::byte, kSize> Bytes() const;

    /** @brief The same key material, compared in constant time. Two empty keys are equal. */
    friend bool operator==(const Key& lhs, const Key& rhs) noexcept
    {
        return lhs._bytes == rhs._bytes;
    }

private:
    friend struct detail::KeyAccess;

    explicit Key(SecureBuffer bytes) noexcept;

    SecureBuffer _bytes;
};

} // namespace pash::algo
