#include "CommandTest.h"

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

TEST_CASE("tree draws a group and everything under it, and counts")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "tree" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/\n"
                     "├── home/\n"
                     "│   └── mail\n"
                     "└── work/\n"
                     "    ├── old/\n"
                     "    ├── github\n"
                     "    ├── gitlab\n"
                     "    └── my entry\n"
                     "\n"
                     "3 groups, 4 entries\n");
}

TEST_CASE("tree -g shows groups only, and -L limits the depth")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "tree", "-g" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/\n├── home/\n└── work/\n    └── old/\n\n3 groups\n");

    f.ClearOutput();
    CHECK(f.Run({ "tree", "-L", "1", "/work" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "/work/\n├── old/\n├── github\n├── gitlab\n└── my entry\n\n1 group, 3 entries\n");

    CHECK(f.Run({ "tree", "-L", "0" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "tree", "/work/github" }) == sdk::ExitCode::Error); // not a group
}
