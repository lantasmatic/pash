#include "pash/algo/SecureBuffer.h"

#include "Internal.h"
#include "pash/algo/Wipe.h"

#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <utility>

namespace pash::algo
{

namespace detail
{

std::size_t RoundUpToPages(std::size_t bytes, std::size_t pageSize)
{
    const std::size_t remainder = bytes % pageSize;
    if (remainder == 0)
    {
        return bytes;
    }
    const std::size_t padding = pageSize - remainder;
    if (bytes > std::numeric_limits<std::size_t>::max() - padding)
    {
        throw std::bad_alloc();
    }
    return bytes + padding;
}

bool ConstantTimeEqual(std::span<const std::byte> lhs, std::span<const std::byte> rhs) noexcept
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }
    // Volatile reads keep the compiler from turning the loop into an early-exit comparison.
    const volatile std::byte* left = lhs.data();
    const volatile std::byte* right = rhs.data();
    std::byte difference{ 0 };
    for (std::size_t i = 0; i < lhs.size(); ++i)
    {
        difference |= left[i] ^ right[i];
    }
    return difference == std::byte{ 0 };
}

bool OverlapPartially(std::span<const std::byte> lhs, std::span<const std::byte> rhs) noexcept
{
    if (lhs.empty() || rhs.empty() || (lhs.data() == rhs.data() && lhs.size() == rhs.size()))
    {
        return false;
    }
    // std::less gives a total order even for pointers into unrelated objects.
    const std::less<const std::byte*> before;
    return before(lhs.data(), rhs.data() + rhs.size()) && before(rhs.data(), lhs.data() + lhs.size());
}

} // namespace detail

SecureBuffer::SecureBuffer(std::size_t size) : _pages(size), _size(size)
{
}

SecureBuffer::SecureBuffer(std::span<const std::byte> bytes) : SecureBuffer(bytes.size())
{
    if (!bytes.empty())
    {
        std::memcpy(Data(), bytes.data(), bytes.size());
    }
}

SecureBuffer::SecureBuffer(SecureBuffer&& other) noexcept
    : _pages(std::move(other._pages)), _size(std::exchange(other._size, 0))
{
}

SecureBuffer& SecureBuffer::operator=(SecureBuffer&& other) noexcept
{
    if (this != &other)
    {
        Clear();
        _pages = std::move(other._pages);
        _size = std::exchange(other._size, 0);
    }
    return *this;
}

SecureBuffer::~SecureBuffer()
{
    Clear();
}

SecureBuffer SecureBuffer::Clone() const
{
    return SecureBuffer(Span());
}

void SecureBuffer::Clear() noexcept
{
    SecureWipe(Data(), _size);
    _pages = detail::Pages();
    _size = 0;
}

bool operator==(const SecureBuffer& lhs, const SecureBuffer& rhs) noexcept
{
    return detail::ConstantTimeEqual(lhs.Span(), rhs.Span());
}

} // namespace pash::algo
