#include "FakeTerminal.h"

#include <pash/console/Progress.h>

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <thread>

using namespace pash::console;
using pash::console::test::FakeConsole;
using pash::console::test::FakeTerminal;

namespace
{

std::size_t Count(const std::string& text, std::string_view piece)
{
    std::size_t count = 0;
    for (std::size_t at = text.find(piece); at != std::string::npos; at = text.find(piece, at + piece.size()))
    {
        ++count;
    }
    return count;
}

// Wait until the spinner thread has drawn something.
bool WaitFor(FakeTerminal& terminal, std::string_view text)
{
    for (int i = 0; i < 2000; ++i)
    {
        if (terminal.Output().find(text) != std::string::npos)
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

} // namespace

TEST_CASE("A progress bar shows its cells and percentage")
{
    FakeConsole fake({ 30, 5 });
    ProgressBar bar(fake.console, "Saving", 8);
    CHECK(bar.Active());
    bar.Update(4);
    // 29 usable columns: "Saving " and " [" … "]  50%" leave 15 cells for the bar.
    const std::string row = fake.Fake().screen.Row(0);
    CHECK(row.starts_with("Saving ["));
    CHECK(row.ends_with("]  50%"));
    CHECK(Count(row, "\xE2\x96\x88") == 7); // full blocks
    CHECK(Count(row, "\xE2\x96\x8C") == 1); // and a half
    CHECK_FALSE(fake.Fake().screen.CursorVisible());

    bar.Update(8);
    CHECK(fake.Fake().screen.Row(0).ends_with("] 100%"));
    CHECK(Count(fake.Fake().screen.Row(0), "\xE2\x96\x88") == 15);

    bar.Finish("Saved");
    CHECK(fake.Fake().screen.Row(0) == "Saved");
    CHECK(fake.Fake().screen.CursorVisible());
    CHECK_FALSE(bar.Active());
}

TEST_CASE("A progress bar redraws only when what it shows changes")
{
    FakeConsole fake({ 30, 5 });
    ProgressBar bar(fake.console, "x", 1000);
    bar.Update(1);
    const std::string before = fake.Fake().TakeOutput();
    bar.Update(2); // still 0%, same cells
    CHECK(fake.Fake().TakeOutput().empty());
    bar.Advance(500);
    CHECK_FALSE(fake.Fake().TakeOutput().empty());
}

TEST_CASE("A narrow terminal drops the label first")
{
    FakeConsole fake({ 20, 5 });
    ProgressBar bar(fake.console, "A long label here", 2);
    bar.Update(1);
    CHECK(fake.Fake().screen.Row(0).starts_with("["));
}

TEST_CASE("An ASCII progress bar")
{
    std::ostringstream out;
    std::ostringstream err;
    ConsoleOptions options;
    options.errIsTerminal = true;
    options.unicode = false;
    FakeTerminal* terminal = nullptr;
    Console console(out, err, options, FakeConsole::Opener({ 30, 5 }, true, terminal));
    ProgressBar bar(console, "", 10);
    bar.Update(5);
    CHECK(terminal->screen.Row(0) == "[###########-----------]  50%");
}

TEST_CASE("Without a terminal on stderr, progress is not drawn and results are plain lines")
{
    FakeConsole fake({ 30, 5 }, false);
    {
        ProgressBar bar(fake.console, "Saving", 2);
        CHECK_FALSE(bar.Active());
        bar.Update(1);
        bar.Finish("Saved");
    }
    {
        Spinner spinner(fake.console, "Working");
        CHECK_FALSE(spinner.Active());
        spinner.Println("step");
        spinner.Succeed("Done");
    }
    CHECK(fake.err.str() == "Saved\nstep\nDone\n");
    CHECK(fake.Fake().output.empty());
}

TEST_CASE("A spinner draws frames, then leaves a result")
{
    FakeConsole fake({ 30, 5 });
    SpinnerOptions options;
    options.interval = std::chrono::milliseconds(1);
    Spinner spinner(fake.console, "Deriving key", options);
    CHECK(spinner.Active());
    CHECK(WaitFor(fake.Fake(), "Deriving key"));
    spinner.Succeed("Unlocked");
    CHECK_FALSE(spinner.Active());
    CHECK(fake.Fake().screen.Row(0) == "\xE2\x9C\x94 Unlocked");
    CHECK(fake.Fake().screen.CursorVisible());
}

TEST_CASE("A spinner prints lines above itself and erases itself when stopped")
{
    FakeConsole fake({ 30, 5 });
    SpinnerOptions options;
    options.interval = std::chrono::milliseconds(1);
    {
        Spinner spinner(fake.console, "Working", options);
        spinner.Println("step 1");
        spinner.SetMessage("Still working");
        CHECK(WaitFor(fake.Fake(), "Still working"));
        spinner.Fail("Failed");
    }
    CHECK(fake.Fake().screen.Text() == "step 1\n\xE2\x9C\x98 Failed");

    FakeConsole quiet({ 30, 5 });
    {
        Spinner spinner(quiet.console, "Working", options);
    }
    CHECK(quiet.Fake().screen.Text().empty());
    CHECK(quiet.Fake().screen.CursorVisible());
}

TEST_CASE("A spinner's message can change while it draws")
{
    FakeConsole fake({ 30, 5 });
    SpinnerOptions options;
    options.interval = std::chrono::milliseconds(1);
    Spinner spinner(fake.console, "start", options);
    for (int i = 0; i < 200; ++i)
    {
        spinner.SetMessage("message " + std::to_string(i));
        if (i % 50 == 0)
        {
            spinner.Println("line " + std::to_string(i));
        }
    }
    spinner.Stop();
    CHECK_FALSE(spinner.Active());
}

TEST_CASE("Only one status widget runs at a time")
{
    FakeConsole fake({ 30, 5 });
    ProgressBar first(fake.console, "first", 10);
    ProgressBar second(fake.console, "second", 10);
    CHECK(first.Active());
    CHECK_FALSE(second.Active());
    first.Finish();
    ProgressBar third(fake.console, "third", 10);
    CHECK(third.Active());
}
