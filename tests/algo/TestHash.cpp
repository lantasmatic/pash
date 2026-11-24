#include "Hex.h"

#include <pash/algo/Hash.h>
#include <pash/algo/Key.h>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <vector>

using namespace pash;
using pash::tests::AsBytes;
using pash::tests::ToHex;

namespace
{

algo::Key CountingKey()
{
    std::array<std::byte, algo::Key::kSize> material{};
    for (std::size_t i = 0; i < material.size(); ++i)
    {
        material[i] = static_cast<std::byte>(i);
    }
    return algo::Key::FromBytes(material);
}

} // namespace

// Expected values: Python's hashlib.blake2b(data, key=bytes(range(32)), digest_size=32), an independent
// implementation of RFC 7693.
TEST_CASE("KeyedHash matches BLAKE2b-256 with a key")
{
    const algo::Key key = CountingKey();
    CHECK(ToHex(algo::KeyedHash(key, {})) == "4e51e7a913fc80137da52880fecca175bf81e117d5c68126dc2774033517ea0d");
    CHECK(ToHex(algo::KeyedHash(key, AsBytes("abc"))) ==
          "d63a32d3e44738d7907f964316c241adaba0abfeabc32349677578a15a203f7f");
}

TEST_CASE("KeyedHash depends on the key and on every byte of the data")
{
    const algo::Key key = CountingKey();
    const algo::Key other = algo::Key::Random();
    CHECK(algo::KeyedHash(key, AsBytes("secret")) == algo::KeyedHash(key, AsBytes("secret")));
    CHECK(algo::KeyedHash(key, AsBytes("secret")) != algo::KeyedHash(other, AsBytes("secret")));
    CHECK(algo::KeyedHash(key, AsBytes("secret")) != algo::KeyedHash(key, AsBytes("secreT")));
    CHECK(algo::KeyedHash(key, AsBytes("secret")) != algo::KeyedHash(key, AsBytes("secret ")));
}

TEST_CASE("KeyedHash rejects an empty key")
{
    const algo::Key none;
    CHECK_THROWS_AS((void)algo::KeyedHash(none, AsBytes("x")), std::invalid_argument);
}
