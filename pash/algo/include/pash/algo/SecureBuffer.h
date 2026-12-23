/**
 * @file SecureBuffer.h
 * @brief A fixed-size byte buffer for secrets.
 */

#pragma once

/**
 * @defgroup algo_api Secret storage and password generation
 * @brief Use SecureString for passwords. Views borrow storage and must never outlive their owner.
 * @see pash::algo
 */

#include "pash/algo/detail/Pages.h"

#include <cstddef>
#include <span>

namespace pash::algo
{

/**
 * @brief A move-only, fixed-size byte buffer for secrets: keys, passwords, decrypted payloads.
 * @details
 * - The memory is whole pages from the operating system, locked into RAM on a best-effort basis (mlock(2) or
 *   VirtualLock) and, on Linux, excluded from core dumps. Locking can fail under a low RLIMIT_MEMLOCK; the buffer
 *   still works, and IsLocked() reports it.
 * - The content is wiped when the buffer is destroyed, cleared or assigned over.
 * - There is no copy constructor. Copies are explicit, with Clone().
 * - Every nonempty buffer owns at least one page, so keep few of them alive: a key, a password, a payload.
 * @ingroup algo_api
 */
class SecureBuffer
{
public:
    /** @brief An empty buffer that owns no memory. */
    SecureBuffer() noexcept = default;

    /**
     * @brief A zero-filled buffer.
     * @param size The size in bytes. 0 gives an empty buffer.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    explicit SecureBuffer(std::size_t size);

    /**
     * @brief A buffer holding a copy of some bytes. Wiping the source is the caller's job.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    explicit SecureBuffer(std::span<const std::byte> bytes);

    /** @brief Take over another buffer, which is left empty. */
    SecureBuffer(SecureBuffer&& other) noexcept;

    /** @brief Wipe this buffer, then take over another one, which is left empty. */
    SecureBuffer& operator=(SecureBuffer&& other) noexcept;

    SecureBuffer(const SecureBuffer&) = delete;
    SecureBuffer& operator=(const SecureBuffer&) = delete;

    ~SecureBuffer();

    /**
     * @brief An independent copy in its own pages.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    [[nodiscard]] SecureBuffer Clone() const;

    /// @brief Borrow writable storage for Size() bytes. Prefer Span() when the size is needed.
    std::byte* Data() noexcept
    {
        return _pages.Data();
    }

    /// @brief Borrow the bytes without copying. Clear() releases the storage.
    const std::byte* Data() const noexcept
    {
        return _pages.Data();
    }

    /// @brief Requested byte count, excluding page padding.
    std::size_t Size() const noexcept
    {
        return _size;
    }

    /// @brief True if the buffer owns no bytes, including after a move.
    bool Empty() const noexcept
    {
        return _size == 0;
    }

    /// @brief Writable view invalidated when the underlying pages are released.
    std::span<std::byte> Span() noexcept
    {
        return { Data(), _size };
    }

    /// @brief Read-only view. Use Clone() for an independent lifetime.
    std::span<const std::byte> Span() const noexcept
    {
        return { Data(), _size };
    }

    /** @brief Whether the operating system agreed to keep the buffer out of swap. Always false when empty. */
    bool IsLocked() const noexcept
    {
        return _pages.IsLocked();
    }

    /** @brief Wipe the content and release the memory. The buffer is empty afterwards. */
    void Clear() noexcept;

    /** @brief Equal size and content. Takes the same time for every pair of contents of a given size. */
    friend bool operator==(const SecureBuffer& lhs, const SecureBuffer& rhs) noexcept;

private:
    detail::Pages _pages;
    std::size_t _size = 0;
};

} // namespace pash::algo
