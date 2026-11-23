#include "Hex.h"

#include <pash/algo/Kdf.h>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace pash;
using pash::tests::AsBytes;
using pash::tests::ToHex;

namespace
{

std::string Derive(std::string_view password, std::string_view salt, algo::KdfParams params)
{
    const algo::Key key = algo::DeriveKey(algo::SecureString(password), AsBytes(salt), params);
    return ToHex(key.Bytes());
}

} // namespace

// Known answers. The first two are the Argon2id (v=19) vectors of the reference implementation's test suite
// (phc-winner-argon2, src/test.c). Every value was also reproduced independently with OpenSSL's Argon2id (through
// Python's `cryptography`), which is the only source for the last two.

TEST_CASE("Argon2id matches the reference vectors")
{
    CHECK(Derive("password", "somesalt", { .memoryKiB = 256, .passes = 2, .lanes = 1 }) ==
          "9dfeb910e80bad0311fee20f9c0e2b12c17987b4cac90c2ef54d5b3021c68bfe");
    // More than one lane: Monocypher 4.0.2 fixed a multi-lane bug.
    CHECK(Derive("password", "somesalt", { .memoryKiB = 256, .passes = 2, .lanes = 2 }) ==
          "6d093c501fd5999645e0ea3bf620d7b8be7fd2db59c20d9fff9539da2bf57037");
}

TEST_CASE("Argon2id rounds memory down to whole segments like the reference")
{
    // 37 KiB with 2 lanes: 4 segments per lane leave 32 usable blocks (RFC 9106 §3.2, m').
    CHECK(Derive("password", "somesalt", { .memoryKiB = 37, .passes = 1, .lanes = 2 }) ==
          "d2d0091b6fd7f570b56c097caa1afb848e320ef41f385f7b3b5b4bdc4bf1526a");
}

TEST_CASE("the default parameters are 64 MiB, 3 passes, 1 lane, and derive the standard Argon2id")
{
    const algo::KdfParams defaults;
    CHECK(defaults.memoryKiB == 65536);
    CHECK(defaults.passes == 3);
    CHECK(defaults.lanes == 1);

    const std::array<std::byte, algo::kSaltSize> salt = [] {
        std::array<std::byte, algo::kSaltSize> bytes{};
        bytes.fill(std::byte{ 0x02 });
        return bytes;
    }();
    const algo::Key key = algo::DeriveKey(algo::SecureString("correct horse battery staple"), salt, defaults);
    CHECK(ToHex(key.Bytes()) == "1096810449d933301800a640fd5cade6dfa0a9d07987e909a9fde0235baa5309");
}

TEST_CASE("the key depends on the password and the salt")
{
    const algo::KdfParams cheap{ .memoryKiB = 64, .passes = 1, .lanes = 1 };
    const std::string base = Derive("password", "somesalt", cheap);
    CHECK(Derive("password", "somesalt", cheap) == base);
    CHECK(Derive("passwore", "somesalt", cheap) != base);
    CHECK(Derive("password", "somesalu", cheap) != base);
    CHECK(Derive("", "somesalt", cheap) != base);
    CHECK(Derive("password", "somesalt", { .memoryKiB = 64, .passes = 2, .lanes = 1 }) != base);
}

TEST_CASE("Argon2 parameters are validated before anything is allocated")
{
    using algo::KdfParams;
    CHECK_NOTHROW(algo::ValidateKdfParams(KdfParams{}));
    CHECK_NOTHROW(algo::ValidateKdfParams({ .memoryKiB = 8, .passes = 1, .lanes = 1 }));
    CHECK_NOTHROW(algo::ValidateKdfParams(
        { .memoryKiB = algo::kMaxKdfMemoryKiB, .passes = algo::kMaxKdfPasses, .lanes = algo::kMaxKdfLanes }));
    // RFC 9106 §4, first recommended option.
    CHECK_NOTHROW(algo::ValidateKdfParams({ .memoryKiB = 2u * 1024 * 1024, .passes = 1, .lanes = 4 }));

    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 64, .passes = 0, .lanes = 1 }), std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 64, .passes = 1, .lanes = 0 }), std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 7, .passes = 1, .lanes = 1 }), std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 31, .passes = 1, .lanes = 4 }), std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = algo::kMaxKdfMemoryKiB + 1, .passes = 1, .lanes = 1 }),
                    std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 64, .passes = algo::kMaxKdfPasses + 1, .lanes = 1 }),
                    std::invalid_argument);
    CHECK_THROWS_AS(algo::ValidateKdfParams({ .memoryKiB = 1024, .passes = 1, .lanes = algo::kMaxKdfLanes + 1 }),
                    std::invalid_argument);

    CHECK_THROWS_WITH_AS(algo::ValidateKdfParams({ .memoryKiB = 64, .passes = 0, .lanes = 1 }),
                         "unsupported Argon2 parameters: passes must be between 1 and 10, got 0",
                         std::invalid_argument);
}

TEST_CASE("DeriveKey rejects bad parameters and short salts")
{
    const algo::SecureString password("password");
    CHECK_THROWS_AS((void)algo::DeriveKey(password, AsBytes("somesalt"), { .memoryKiB = 64, .passes = 0, .lanes = 1 }),
                    std::invalid_argument);
    CHECK_THROWS_AS((void)algo::DeriveKey(password, AsBytes("short"), { .memoryKiB = 64, .passes = 1, .lanes = 1 }),
                    std::invalid_argument);
}
