#include <pash/algo/Wipe.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>

TEST_CASE("SecureWipe zeroes the whole buffer")
{
    std::array<std::byte, 33> secret{};
    secret.fill(std::byte{ 0xAB });

    pash::algo::SecureWipe(secret);

    CHECK(std::all_of(secret.begin(), secret.end(), [](std::byte b) { return b == std::byte{ 0 }; }));
}

TEST_CASE("SecureWipe tolerates an empty region")
{
    CHECK_NOTHROW(pash::algo::SecureWipe(nullptr, 0));
    CHECK_NOTHROW(pash::algo::SecureWipe(std::span<std::byte>{}));
}
