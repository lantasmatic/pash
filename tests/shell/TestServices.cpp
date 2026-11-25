#include "ServicesImpl.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Secret.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <deque>
#include <string>

using namespace pash;
using namespace pash::shell;

namespace
{

ServicesImpl::InputReader Lines(std::deque<std::string> lines)
{
    return [lines = std::move(lines)](console::SecretSink& out) mutable {
        out.Clear();
        if (lines.empty())
        {
            return false;
        }
        out.Append(lines.front());
        lines.pop_front();
        return true;
    };
}

} // namespace

TEST_CASE("standard input is read a line at a time, or whole")
{
    ServicesImpl services;
    algo::SecureString text;
    console::SecretSinkFor sink(text);

    // No input at all: nothing to read.
    CHECK_FALSE(services.ReadInputLine(sink));
    services.ReadInput(sink, 100);
    CHECK(text.View().empty());

    services.SetInputReader(Lines({ "first", "", "third", "fourth" }));
    REQUIRE(services.ReadInputLine(sink));
    CHECK(text.View() == "first");
    services.ReadInput(sink, 100); // the rest, lines joined without a final line break
    CHECK(text.View() == "\nthird\nfourth");
    CHECK_FALSE(services.ReadInputLine(sink));
    CHECK(text.View().empty());
}

TEST_CASE("reading the whole input stops at the limit")
{
    ServicesImpl services;
    algo::SecureString text;
    console::SecretSinkFor sink(text);
    services.SetInputReader(Lines({ "12345", "678" }));
    CHECK_THROWS_WITH_AS(services.ReadInput(sink, 8), "the input is longer than 8 bytes", sdk::Error);
    CHECK(text.View().empty());

    services.SetInputReader(Lines({ "12345", "67" }));
    services.ReadInput(sink, 8);
    CHECK(text.View() == "12345\n67");
}
