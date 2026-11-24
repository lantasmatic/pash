#include <pash/console/History.h>

#include <doctest/doctest.h>

#include <stdexcept>

using pash::console::History;
using pash::console::HistoryOptions;

TEST_CASE("History records lines, oldest first")
{
    History history;
    CHECK(history.Empty());
    CHECK(history.Add("ls"));
    CHECK(history.Add("cat /work/github"));
    REQUIRE(history.Size() == 2);
    CHECK(history.At(0) == "ls");
    CHECK(history.At(1) == "cat /work/github");
    CHECK_THROWS_AS(history.At(2), std::out_of_range);
}

TEST_CASE("History skips empty lines, repeats and lines starting with a space")
{
    History history;
    CHECK_FALSE(history.Add(""));
    CHECK(history.Add("ls"));
    CHECK_FALSE(history.Add("ls"));
    CHECK(history.Add("pwd"));
    CHECK(history.Add("ls")); // not a repeat of the previous line
    CHECK_FALSE(history.Add(" set /work/github password hunter2"));
    CHECK(history.Size() == 3);
}

TEST_CASE("History options can keep repeats and spaced lines")
{
    HistoryOptions options;
    options.ignoreDuplicates = false;
    options.ignoreSpace = false;
    History history(options);
    CHECK(history.Add("ls"));
    CHECK(history.Add("ls"));
    CHECK(history.Add(" ls"));
    CHECK(history.Size() == 3);
}

TEST_CASE("History drops its oldest lines beyond its capacity")
{
    HistoryOptions options;
    options.capacity = 2;
    History history(options);
    history.Add("one");
    history.Add("two");
    history.Add("three");
    REQUIRE(history.Size() == 2);
    CHECK(history.At(0) == "two");
    CHECK(history.At(1) == "three");
}

TEST_CASE("History can be cleared")
{
    History history;
    history.Add("one");
    history.Clear();
    CHECK(history.Empty());
    CHECK(history.Add("one"));
}
