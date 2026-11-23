#include <pash/sdk/Handshake.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash::sdk;

TEST_CASE("the host fills in its side of the handshake")
{
    const PashHandshake handshake = detail::MakeHostHandshake();

    CHECK(handshake.magic == kHandshakeMagic);
    CHECK(handshake.size == sizeof(PashHandshake));
    CHECK(handshake.apiMajor == PASH_SDK_API_MAJOR);
    CHECK(handshake.apiMinor == PASH_SDK_API_MINOR);
    CHECK(std::string(handshake.abiTag) == PASH_ABI_TAG);
    CHECK(handshake.outAbiTag == nullptr);
    CHECK(handshake.outError == nullptr);
    CHECK(handshake.outPlugin == nullptr);
}

TEST_CASE("a plugin built from the same SDK is accepted and reports its side")
{
    PashHandshake handshake = detail::MakeHostHandshake();

    CHECK(detail::Accept(&handshake));
    CHECK(handshake.outError == nullptr);
    CHECK(handshake.outApiMajor == PASH_SDK_API_MAJOR);
    CHECK(handshake.outApiMinor == PASH_SDK_API_MINOR);
    CHECK(std::string(handshake.outAbiTag) == PASH_ABI_TAG);
}

TEST_CASE("a different SDK major version is rejected")
{
    PashHandshake handshake = detail::MakeHostHandshake();

    const char* error = detail::CheckHandshake(&handshake, PASH_SDK_API_MAJOR + 1, 0, PASH_ABI_TAG);

    REQUIRE(error != nullptr);
    CHECK(handshake.outError == error);
    CHECK(handshake.outApiMajor == PASH_SDK_API_MAJOR + 1);
}

TEST_CASE("minor versions: older plugins load into newer hosts, not the other way round")
{
    PashHandshake handshake = detail::MakeHostHandshake();
    CHECK(detail::CheckHandshake(&handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR + 1, PASH_ABI_TAG) != nullptr);

    handshake = detail::MakeHostHandshake();
    handshake.apiMinor = PASH_SDK_API_MINOR + 1; // a newer host
    CHECK(detail::CheckHandshake(&handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR, PASH_ABI_TAG) == nullptr);
}

TEST_CASE("a different ABI tag is rejected")
{
    PashHandshake handshake = detail::MakeHostHandshake();
    CHECK(detail::CheckHandshake(&handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR, "some/other/abi") != nullptr);

    handshake = detail::MakeHostHandshake();
    handshake.abiTag = nullptr;
    CHECK(detail::CheckHandshake(&handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR, PASH_ABI_TAG) != nullptr);
}

TEST_CASE("an unknown or smaller handshake is refused without writing back")
{
    CHECK_FALSE(detail::Accept(nullptr));

    PashHandshake handshake = detail::MakeHostHandshake();
    handshake.magic = 0;
    handshake.outApiMajor = 77;
    CHECK_FALSE(detail::Accept(&handshake));
    CHECK(handshake.outApiMajor == 77);

    handshake = detail::MakeHostHandshake();
    handshake.size = sizeof(PashHandshake) - 1; // an older host with a smaller struct
    handshake.outApiMajor = 77;
    CHECK_FALSE(detail::Accept(&handshake));
    CHECK(handshake.outApiMajor == 77);
}

TEST_CASE("the ABI tag records the toolchain")
{
    const std::string tag = PASH_ABI_TAG;

    CHECK(tag.find("/std") != std::string::npos);
    // CLI11 is private to the shell, so its version is not part of the plugin ABI.
    CHECK(tag.find("cli11") == std::string::npos);
    CHECK(tag.ends_with("/sdk" PASH_DETAIL_STRINGIFY(PASH_SDK_API_MAJOR)));
    CHECK(tag.find("unknown") == std::string::npos);
}
