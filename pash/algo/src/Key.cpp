#include "pash/algo/Key.h"

#include "pash/algo/Random.h"

#include <stdexcept>
#include <utility>

namespace pash::algo
{

Key::Key(SecureBuffer bytes) noexcept : _bytes(std::move(bytes))
{
}

Key Key::Random()
{
    SecureBuffer bytes(kSize);
    RandomBytes(bytes.Span());
    return Key(std::move(bytes));
}

Key Key::FromBytes(std::span<const std::byte, kSize> bytes)
{
    return Key(SecureBuffer(bytes));
}

Key Key::Clone() const
{
    return Key(_bytes.Clone());
}

std::span<const std::byte, Key::kSize> Key::Bytes() const
{
    if (_bytes.Size() != kSize)
    {
        throw std::invalid_argument("the key is empty");
    }
    return std::span<const std::byte, kSize>(_bytes.Data(), kSize);
}

} // namespace pash::algo
