#include "Hex.h"

#include <pash/algo/Aead.h>
#include <pash/algo/Random.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace pash;
using pash::tests::AsBytes;
using pash::tests::FromHex;
using pash::tests::ToHex;

namespace
{

using Nonce = std::array<std::byte, algo::kNonceSize>;
using Tag = std::array<std::byte, algo::kTagSize>;

/** @brief A sealed message, kept together so it can be tampered with field by field. */
struct Sealed
{
    algo::Key key = algo::Key::Random();
    Nonce nonce{};
    std::vector<std::byte> ad;
    std::vector<std::byte> cipher;
    Tag tag{};
};

constexpr std::string_view kPlain = "attack at dawn";

Sealed SealSample()
{
    Sealed message;
    algo::RandomBytes(message.nonce);
    message.ad = { std::byte{ 'h' }, std::byte{ 'd' }, std::byte{ 'r' } };
    message.cipher.resize(kPlain.size());
    algo::Seal(message.cipher, message.tag, message.key, message.nonce, message.ad, AsBytes(kPlain));
    return message;
}

/** @brief Open into a buffer pre-filled with a marker, to see whether anything was written. */
bool OpenSample(const Sealed& message, std::vector<std::byte>& plain)
{
    plain.assign(message.cipher.size(), std::byte{ 0xEE });
    return algo::Open(plain, message.key, message.nonce, message.ad, message.cipher, message.tag);
}

bool Untouched(const std::vector<std::byte>& plain)
{
    return std::all_of(plain.begin(), plain.end(), [](std::byte b) { return b == std::byte{ 0xEE }; });
}

} // namespace

// AEAD_XChaCha20_Poly1305 test vector from draft-irtf-cfrg-xchacha-03, appendix A.3.1. Also reproduced independently
// with a Python HChaCha20 and the `cryptography` package's RFC 8439 ChaCha20-Poly1305.
TEST_CASE("XChaCha20-Poly1305 matches the draft-irtf-cfrg-xchacha test vector")
{
    const std::string_view plain = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for "
                                   "the future, sunscreen would be it.";
    const std::vector<std::byte> ad = FromHex("50515253c0c1c2c3c4c5c6c7");
    const std::vector<std::byte> keyBytes = FromHex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    const std::vector<std::byte> nonceBytes = FromHex("404142434445464748494a4b4c4d4e4f5051525354555657");
    const std::string expectedCipher = "bd6d179d3e83d43b9576579493c0e939572a1700252bfaccbed2902c21396cbb"
                                       "731c7f1b0b4aa6440bf3a82f4eda7e39ae64c6708c54c216cb96b72e1213b452"
                                       "2f8c9ba40db5d945b11b69b982c1bb9e3f3fac2bc369488f76b2383565d3fff9"
                                       "21f9664c97637da9768812f615c68b13b52e";
    const std::string expectedTag = "c0875924c1c7987947deafd8780acf49";

    const algo::Key key = algo::Key::FromBytes(std::span<const std::byte, algo::Key::kSize>(keyBytes));
    const std::span<const std::byte, algo::kNonceSize> nonce(nonceBytes);

    std::vector<std::byte> cipher(plain.size());
    Tag tag{};
    algo::Seal(cipher, tag, key, nonce, ad, AsBytes(plain));
    CHECK(ToHex(cipher) == expectedCipher);
    CHECK(ToHex(tag) == expectedTag);

    std::vector<std::byte> opened(cipher.size());
    REQUIRE(algo::Open(opened, key, nonce, ad, cipher, tag));
    CHECK(std::ranges::equal(opened, AsBytes(plain)));
}

TEST_CASE("Seal and Open round-trip, also in place")
{
    const Sealed message = SealSample();
    std::vector<std::byte> plain;
    REQUIRE(OpenSample(message, plain));
    CHECK(std::ranges::equal(plain, AsBytes(kPlain)));

    // In place: the buffer holds the plaintext, then the ciphertext, then the plaintext again.
    const std::span<const std::byte> plainBytes = AsBytes(kPlain);
    std::vector<std::byte> buffer(plainBytes.begin(), plainBytes.end());
    Tag tag{};
    algo::Seal(buffer, tag, message.key, message.nonce, message.ad, buffer);
    CHECK(std::ranges::equal(buffer, message.cipher));
    REQUIRE(algo::Open(buffer, message.key, message.nonce, message.ad, buffer, tag));
    CHECK(std::ranges::equal(buffer, AsBytes(kPlain)));
}

TEST_CASE("an empty message still authenticates its associated data")
{
    const algo::Key key = algo::Key::Random();
    Nonce nonce{};
    algo::RandomBytes(nonce);
    const std::vector<std::byte> ad = FromHex("0102");
    Tag tag{};
    algo::Seal({}, tag, key, nonce, ad, {});

    CHECK(algo::Open({}, key, nonce, ad, {}, tag));
    CHECK_FALSE(algo::Open({}, key, nonce, FromHex("0103"), {}, tag));
    CHECK_FALSE(algo::Open({}, key, nonce, {}, {}, tag));
}

TEST_CASE("any tampering makes Open fail without writing the plaintext")
{
    std::vector<std::byte> plain;

    SUBCASE("ciphertext")
    {
        Sealed message = SealSample();
        message.cipher.back() ^= std::byte{ 0x01 };
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
    SUBCASE("tag")
    {
        Sealed message = SealSample();
        message.tag[0] ^= std::byte{ 0x80 };
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
    SUBCASE("associated data")
    {
        Sealed message = SealSample();
        message.ad[1] ^= std::byte{ 0x01 };
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
    SUBCASE("associated data dropped")
    {
        Sealed message = SealSample();
        message.ad.clear();
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
    SUBCASE("nonce")
    {
        Sealed message = SealSample();
        message.nonce[algo::kNonceSize - 1] ^= std::byte{ 0x01 };
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
    SUBCASE("key")
    {
        Sealed message = SealSample();
        message.key = algo::Key::Random();
        CHECK_FALSE(OpenSample(message, plain));
        CHECK(Untouched(plain));
    }
}

TEST_CASE("Seal and Open reject bad buffers and empty keys")
{
    const Sealed message = SealSample();
    std::vector<std::byte> wrongSize(kPlain.size() + 1);
    Tag tag{};

    CHECK_THROWS_AS(algo::Seal(wrongSize, tag, message.key, message.nonce, message.ad, AsBytes(kPlain)),
                    std::invalid_argument);
    CHECK_THROWS_AS((void)algo::Open(wrongSize, message.key, message.nonce, message.ad, message.cipher, message.tag),
                    std::invalid_argument);

    // Shifted by one byte: overlapping, but not the same buffer.
    std::vector<std::byte> buffer(kPlain.size() + 1);
    const std::span<std::byte> output = std::span(buffer).first(kPlain.size());
    const std::span<const std::byte> input = std::span(buffer).last(kPlain.size());
    CHECK_THROWS_AS(algo::Seal(output, tag, message.key, message.nonce, message.ad, input), std::invalid_argument);
    CHECK_THROWS_AS((void)algo::Open(output, message.key, message.nonce, message.ad, input, message.tag),
                    std::invalid_argument);

    const algo::Key empty;
    std::vector<std::byte> cipher(kPlain.size());
    CHECK_THROWS_AS(algo::Seal(cipher, tag, empty, message.nonce, message.ad, AsBytes(kPlain)), std::invalid_argument);
    CHECK_THROWS_AS((void)algo::Open(cipher, empty, message.nonce, message.ad, message.cipher, message.tag),
                    std::invalid_argument);
}
