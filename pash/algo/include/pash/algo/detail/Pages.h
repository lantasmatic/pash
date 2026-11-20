/**
 * @file Pages.h
 * @brief Whole pages of memory taken straight from the operating system. Internal to algo.
 */

#pragma once

#include <cstddef>
#include <utility>

namespace pash::algo::detail
{

/**
 * @brief Owns whole pages mapped from the operating system, locked into RAM on a best-effort basis.
 * @details The building block of SecureBuffer and of the Argon2 work area.
 * - Memory comes from mmap(2) or VirtualAlloc, never from the C++ heap, so pages mapped by one binary can be released
 *   by another.
 * - Locking is per page and not reference-counted by the operating system, which is why every allocation owns its
 *   pages exclusively: two buffers sharing a page would unlock each other.
 * - Pages does not wipe. Its owner wipes before releasing.
 */
class Pages
{
public:
    Pages() noexcept = default;

    /**
     * @brief Map zero-filled pages.
     * @param minimumBytes The number of bytes needed, rounded up to whole pages. 0 maps nothing.
     * @throws std::bad_alloc If the operating system cannot map the pages.
     */
    explicit Pages(std::size_t minimumBytes);

    Pages(Pages&& other) noexcept
        : _data(std::exchange(other._data, nullptr)), _capacity(std::exchange(other._capacity, 0)),
          _locked(std::exchange(other._locked, false))
    {
    }

    Pages& operator=(Pages&& other) noexcept
    {
        if (this != &other)
        {
            Release();
            _data = std::exchange(other._data, nullptr);
            _capacity = std::exchange(other._capacity, 0);
            _locked = std::exchange(other._locked, false);
        }
        return *this;
    }

    Pages(const Pages&) = delete;
    Pages& operator=(const Pages&) = delete;

    ~Pages()
    {
        Release();
    }

    std::byte* Data() const noexcept
    {
        return _data;
    }

    /** @brief The mapped size, a multiple of the page size. */
    std::size_t Capacity() const noexcept
    {
        return _capacity;
    }

    /** @brief Whether the operating system agreed to keep these pages out of swap. */
    bool IsLocked() const noexcept
    {
        return _locked;
    }

private:
    /** @brief Unlock and unmap, leaving this object empty. Implemented per platform. */
    void Release() noexcept;

    std::byte* _data = nullptr;
    std::size_t _capacity = 0;
    bool _locked = false;
};

} // namespace pash::algo::detail
