#include <pash/console/Console.h>

#include <doctest/doctest.h>

#include <ostream>
#include <sstream>

TEST_CASE("Console routes data and diagnostics to separate streams")
{
    std::ostringstream out;
    std::ostringstream err;
    pash::console::Console console(out, err, false);

    console.Out() << "data";
    console.Err() << "diagnostic";

    CHECK(out.str() == "data");
    CHECK(err.str() == "diagnostic");
    CHECK_FALSE(console.IsInteractive());
}

TEST_CASE("Console remembers whether a user is at a terminal")
{
    std::ostringstream out;
    std::ostringstream err;
    CHECK(pash::console::Console(out, err, true).IsInteractive());
}
