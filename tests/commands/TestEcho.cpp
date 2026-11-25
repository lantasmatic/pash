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
