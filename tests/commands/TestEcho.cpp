#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("echo prints its arguments")
{
    CommandFixture f;
    CHECK(f.Run({ "echo", "hello", "my world" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "hello my world\n");
    f.ClearOutput();
    CHECK(f.Run({ "echo", "-n", "no", "newline" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "no newline");
    f.ClearOutput();
    CHECK(f.Run({ "echo" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "\n");
    f.ClearOutput();
    CHECK(f.Run({ "echo", "--", "-n" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "-n\n");
    CHECK(f.source->requests.empty()); // no password for echo
}

TEST_CASE("echo highlights URLs while preserving spacing and -n")
{
    CommandFixture f;
    constexpr auto depth = console::ColorDepth::Basic;
    f.fake.console.SetColors(depth, depth, depth);
    REQUIRE(f.Run({ "echo", "-n", "see", "(https://example.org)." }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "see (" + console::Paint("https://example.org", console::styles::Link, depth) + ").");
}
