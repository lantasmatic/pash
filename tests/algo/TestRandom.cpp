#include <pash/algo/Random.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace
{

bool AllZero(std::span<const std::byte> bytes)
{
    return std::all_of(bytes.begin(), bytes.end(), [](std::byte b) { return b == std::byte{ 0 }; });
}

} // namespace

TEST_CASE("RandomBytes fills the buffer with fresh bytes")
{
    std::array<std::byte, 64> first{};
    std::array<std::byte, 64> second{};
    pash::algo::RandomBytes(first);
    pash::algo::RandomBytes(second);

    // Each check fails by chance with probability 2^-512.
    CHECK_FALSE(AllZero(first));
    CHECK(first != second);
}

TEST_CASE("RandomBytes accepts an empty buffer")
{
    CHECK_NOTHROW(pash::algo::RandomBytes({}));
}

TEST_CASE("RandomBytes fills large buffers to the end")
{
    std::vector<std::byte> buffer(1 << 20);
    pash::algo::RandomBytes(buffer);
    CHECK_FALSE(AllZero(std::span(buffer).last(64)));
}
