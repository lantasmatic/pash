#include "pash/algo/Aead.h"

#include "Internal.h"

#include <monocypher.h>

#include <stdexcept>

namespace pash::algo
{

namespace
{

void CheckBuffers(std::span<const std::byte> output, std::span<const std::byte> input)
{
    if (output.size() != input.size())
    {
        throw std::invalid_argument("the output buffer must be as large as the input");
    }
    if (detail::OverlapPartially(output, input))
    {
        throw std::invalid_argument("the input and output buffers overlap");
    }
}

} // namespace

void Seal(std::span<std::byte> cipher, std::span<std::byte, kTagSize> tag, const Key& key,
          std::span<const std::byte, kNonceSize> nonce, std::span<const std::byte> ad, std::span<const std::byte> plain)
{
    CheckBuffers(cipher, plain);
    crypto_aead_lock(detail::U8(cipher.data()), detail::U8(tag.data()), detail::U8(key.Bytes().data()),
                     detail::U8(nonce.data()), detail::U8(ad.data()), ad.size(), detail::U8(plain.data()),
                     plain.size());
}

bool Open(std::span<std::byte> plain, const Key& key, std::span<const std::byte, kNonceSize> nonce,
          std::span<const std::byte> ad, std::span<const std::byte> cipher, std::span<const std::byte, kTagSize> tag)
{
    CheckBuffers(plain, cipher);
    // Monocypher checks the tag first and writes the plaintext only if it matches.
    return crypto_aead_unlock(detail::U8(plain.data()), detail::U8(tag.data()), detail::U8(key.Bytes().data()),
                              detail::U8(nonce.data()), detail::U8(ad.data()), ad.size(), detail::U8(cipher.data()),
                              cipher.size()) == 0;
}

} // namespace pash::algo
