#include <pash/algo/Key.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <utility>

using pash::algo::Key;

TEST_CASE("random keys are 32 fresh bytes")
{
    const Key a = Key::Random();
    const Key b = Key::Random();
    CHECK_FALSE(a.Empty());
    CHECK(a.Bytes().size() == 32);
    // Fails by chance with probability 2^-256.
    CHECK_FALSE(std::ranges::equal(a.Bytes(), b.Bytes()));
}

TEST_CASE("FromBytes and Clone keep the key material")
{
    std::array<std::byte, Key::kSize> material{};
    for (std::size_t i = 0; i < material.size(); ++i)
    {
        material[i] = static_cast<std::byte>(i);
    }

    const Key key = Key::FromBytes(material);
    CHECK(std::ranges::equal(key.Bytes(), material));

    const Key copy = key.Clone();
    CHECK(std::ranges::equal(copy.Bytes(), material));
    CHECK(copy.Bytes().data() != key.Bytes().data());
}

TEST_CASE("default-constructed and moved-from keys are empty")
{
    const Key none;
    CHECK(none.Empty());
    CHECK_THROWS_AS((void)none.Bytes(), std::invalid_argument);
    CHECK(none.Clone().Empty());

    Key source = Key::Random();
    const Key target = std::move(source);
    CHECK(source.Empty()); // NOLINT(bugprone-use-after-move): the moved-from state is what is tested
    CHECK_FALSE(target.Empty());
}
