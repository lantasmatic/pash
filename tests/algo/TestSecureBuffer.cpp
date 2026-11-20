#include <pash/algo/SecureBuffer.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

using pash::algo::SecureBuffer;

namespace
{

bool AllZero(std::span<const std::byte> bytes)
{
    return std::all_of(bytes.begin(), bytes.end(), [](std::byte b) { return b == std::byte{ 0 }; });
}

constexpr std::array<std::byte, 4> kSample{ std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };

} // namespace

TEST_CASE("SecureBuffer starts zero-filled")
{
    SecureBuffer buffer(100);
    CHECK(buffer.Size() == 100);
    CHECK_FALSE(buffer.Empty());
    CHECK(buffer.Data() != nullptr);
    CHECK(AllZero(buffer.Span()));
}

TEST_CASE("SecureBuffer copies the bytes it is given, and Clone is a deep copy")
{
    SecureBuffer original{ std::span<const std::byte>(kSample) };
    CHECK(std::ranges::equal(original.Span(), kSample));

    SecureBuffer copy = original.Clone();
    CHECK(copy == original);
    CHECK(copy.Data() != original.Data());

    copy.Span()[0] = std::byte{ 9 };
    CHECK(original.Span()[0] == std::byte{ 1 });
    CHECK_FALSE(copy == original);
}

TEST_CASE("moving a SecureBuffer leaves the source empty")
{
    SecureBuffer source{ std::span<const std::byte>(kSample) };
    const std::byte* data = source.Data();

    SecureBuffer target(std::move(source));
    CHECK(source.Empty()); // NOLINT(bugprone-use-after-move): the moved-from state is what is tested
    CHECK(source.Data() == nullptr);
    CHECK(target.Data() == data);
    CHECK(std::ranges::equal(target.Span(), kSample));

    SecureBuffer assigned(8);
    assigned = std::move(target);
    CHECK(target.Empty()); // NOLINT(bugprone-use-after-move)
    CHECK(assigned.Data() == data);
    CHECK(assigned.Size() == kSample.size());
}

TEST_CASE("Clear releases the buffer")
{
    SecureBuffer buffer{ std::span<const std::byte>(kSample) };
    buffer.Clear();
    CHECK(buffer.Empty());
    CHECK(buffer.Data() == nullptr);
    CHECK_FALSE(buffer.IsLocked());
    CHECK_NOTHROW(buffer.Clear());
}

TEST_CASE("an empty SecureBuffer owns no memory")
{
    SecureBuffer none;
    SecureBuffer zero(0);
    CHECK(none.Empty());
    CHECK(zero.Empty());
    CHECK(none.Data() == nullptr);
    CHECK(zero.Data() == nullptr);
    CHECK_FALSE(none.IsLocked());
    CHECK(none == zero);
    CHECK(none.Clone().Empty());
}

TEST_CASE("a large SecureBuffer is usable to its end")
{
    SecureBuffer buffer(std::size_t{ 1 } << 20);
    CHECK(AllZero(buffer.Span().last(4096)));
    buffer.Span().back() = std::byte{ 0x5A };
    CHECK(buffer.Span().back() == std::byte{ 0x5A });
    // Whether the operating system locks this much memory depends on RLIMIT_MEMLOCK, so it is not asserted.
    MESSAGE("1 MiB SecureBuffer locked: " << buffer.IsLocked());
}

TEST_CASE("SecureBuffer equality compares size and content")
{
    const SecureBuffer a{ std::span<const std::byte>(kSample) };
    const SecureBuffer prefix{ std::span<const std::byte>(kSample).first(3) };
    CHECK(a == a.Clone());
    CHECK_FALSE(a == prefix);
    CHECK_FALSE(a == SecureBuffer(kSample.size()));
}
