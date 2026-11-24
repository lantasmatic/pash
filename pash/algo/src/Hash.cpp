#include "pash/algo/Hash.h"

#include "Internal.h"

#include <monocypher.h>

namespace pash::algo
{

Digest KeyedHash(const Key& key, std::span<const std::byte> data)
{
    const std::span<const std::byte, Key::kSize> bytes = key.Bytes(); // throws for an empty key
    Digest digest{};
    crypto_blake2b_keyed(detail::U8(digest.data()), digest.size(), detail::U8(bytes.data()), bytes.size(),
                         detail::U8(data.data()), data.size());
    return digest;
}

} // namespace pash::algo
