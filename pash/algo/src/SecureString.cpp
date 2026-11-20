#include "pash/algo/SecureString.h"

#include "Internal.h"
#include "pash/algo/Wipe.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

namespace pash::algo
{

namespace
{

// A typed password fits in the first allocation, so a prompt normally never reallocates.
constexpr std::size_t kMinimumCapacity = 128;

} // namespace

SecureString::SecureString(std::string_view text)
{
    Append(text);
}

SecureString::SecureString(SecureString&& other) noexcept
    : _storage(std::move(other._storage)), _size(std::exchange(other._size, 0))
{
}

SecureString& SecureString::operator=(SecureString&& other) noexcept
{
    if (this != &other)
    {
        _storage = std::move(other._storage); // wipes the old text
        _size = std::exchange(other._size, 0);
    }
    return *this;
}

SecureString SecureString::Clone() const
{
    return SecureString(View());
}

void SecureString::Append(std::string_view text)
{
    if (text.empty())
    {
        return;
    }
    if (text.size() > std::numeric_limits<std::size_t>::max() - _size)
    {
        throw std::bad_alloc();
    }

    const std::size_t size = _size + text.size();
    if (size <= _storage.Size())
    {
        // `text` may view this string, but only its first _size bytes, which are not written here.
        std::memcpy(_storage.Data() + _size, text.data(), text.size());
        _size = size;
        return;
    }

    // Grow geometrically. Both copies are made before the old storage is wiped, so `text` may view this string.
    const std::size_t doubled =
        _storage.Size() > std::numeric_limits<std::size_t>::max() / 2 ? size : _storage.Size() * 2;
    SecureBuffer grown(std::max({ size, doubled, kMinimumCapacity }));
    if (_size > 0)
    {
        std::memcpy(grown.Data(), _storage.Data(), _size);
    }
    std::memcpy(grown.Data() + _size, text.data(), text.size());
    _storage = std::move(grown);
    _size = size;
}

void SecureString::Append(char c)
{
    Append(std::string_view(&c, 1));
}

void SecureString::Truncate(std::size_t size) noexcept
{
    if (size < _size)
    {
        SecureWipe(_storage.Data() + size, _size - size);
        _size = size;
    }
}

void SecureString::Clear() noexcept
{
    _storage.Clear();
    _size = 0;
}

bool operator==(const SecureString& lhs, const SecureString& rhs) noexcept
{
    return detail::ConstantTimeEqual(lhs.Bytes(), rhs.Bytes());
}

} // namespace pash::algo
