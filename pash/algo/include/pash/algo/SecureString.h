/**
 * @file SecureString.h
 * @brief Growable text for passwords.
 */

#pragma once

#include "pash/algo/SecureBuffer.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace pash::algo
{

/**
 * @brief Move-only, growable UTF-8 text kept in a SecureBuffer. Holds master passwords.
 * @details
 * - Built one keystroke at a time by a password prompt, or from a password source in one go.
 * - Growing moves the text into a larger SecureBuffer and wipes the old one, so no copy is left behind.
 * - The text is not NUL-terminated. Use View() or Bytes().
 * - Like SecureBuffer, it is copied only explicitly, with Clone().
 * @ingroup algo_api
 */
class SecureString
{
public:
    SecureString() noexcept = default;

    /**
     * @brief A copy of some text. Wiping the source is the caller's job.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    explicit SecureString(std::string_view text);

    /** @brief Take over another string, which is left empty. */
    SecureString(SecureString&& other) noexcept;

    /** @brief Wipe this string, then take over another one, which is left empty. */
    SecureString& operator=(SecureString&& other) noexcept;

    SecureString(const SecureString&) = delete;
    SecureString& operator=(const SecureString&) = delete;

    ~SecureString() = default;

    /**
     * @brief An independent copy.
     * @throws std::bad_alloc If the memory cannot be mapped.
     */
    [[nodiscard]] SecureString Clone() const;

    /**
     * @brief Append text. The text may be a view of this string.
     * @throws std::bad_alloc If the memory cannot be mapped. The string is unchanged then.
     */
    void Append(std::string_view text);

    /**
     * @brief Append one byte.
     * @throws std::bad_alloc If the memory cannot be mapped. The string is unchanged then.
     */
    void Append(char c);

    /**
     * @brief Shorten to a number of bytes, wiping the removed tail. Does nothing if the string is not longer.
     * @details Removing whole characters is the caller's job: a prompt knows where the last UTF-8 sequence starts.
     */
    void Truncate(std::size_t size) noexcept;

    /** @brief Wipe the text and release the memory. */
    void Clear() noexcept;

    /**
     * @brief Borrow the current text without a terminating NUL.
     * @warning Reacquire the view after any mutation. Copying it into a std::string puts the copy outside
     * this object's wipe policy.
     */
    std::string_view View() const noexcept
    {
        return { reinterpret_cast<const char*>(_storage.Data()), _size };
    }

    /// @brief Borrow the same storage as View() for byte-oriented interfaces.
    std::span<const std::byte> Bytes() const noexcept
    {
        return { _storage.Data(), _size };
    }

    /// @brief Current length in bytes. A UTF-8 character may use several bytes.
    std::size_t Size() const noexcept
    {
        return _size;
    }

    /// @brief True when no text is stored, even if capacity remains after Truncate().
    bool Empty() const noexcept
    {
        return _size == 0;
    }

    /** @brief Equal text. Takes the same time for every pair of texts of a given length. */
    friend bool operator==(const SecureString& lhs, const SecureString& rhs) noexcept;

private:
    SecureBuffer _storage; // its size is the capacity
    std::size_t _size = 0;
};

} // namespace pash::algo
