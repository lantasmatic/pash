#include <pash/console/ConsoleIO.h>

#include <doctest/doctest.h>

#include <ostream>
#include <sstream>

using namespace pash::console;

TEST_CASE("Console routes data and diagnostics to separate streams")
{
    std::ostringstream out;
    std::ostringstream err;
    Console console(out, err);

    console.Out() << "data";
    console.Err() << "diagnostic";

    CHECK(out.str() == "data");
    CHECK(err.str() == "diagnostic");
    CHECK_FALSE(console.IsInteractive());
    CHECK_FALSE(console.ErrIsTerminal());
}

TEST_CASE("Console remembers how its streams are connected")
{
    std::ostringstream out;
    std::ostringstream err;
    ConsoleOptions options;
    options.interactive = true;
    options.outIsTerminal = true;
    options.errIsTerminal = true;
    options.unicode = false;
    Console console(out, err, options);
    CHECK(console.IsInteractive());
    CHECK(console.OutIsTerminal());
    CHECK(console.ErrIsTerminal());
    CHECK_FALSE(console.Unicode());
}

TEST_CASE("The terminal is opened when first needed, and only once")
{
    std::ostringstream out;
    std::ostringstream err;
    int opened = 0;
    Console console(out, err, {}, [&opened]() -> std::unique_ptr<Terminal> {
        ++opened;
        return nullptr;
    });
    CHECK(opened == 0);
    CHECK(console.GetTerminal() == nullptr);
    CHECK(console.GetTerminal() == nullptr);
    CHECK(opened == 1);

    Console without(out, err);
    CHECK(without.GetTerminal() == nullptr);
}

TEST_CASE("Colors are set per stream")
{
    std::ostringstream out;
    std::ostringstream err;
    Console console(out, err);
    CHECK(ColorOf(out) == ColorDepth::None);

    console.SetColors(ColorDepth::Basic, ColorDepth::None, ColorDepth::Indexed);
    CHECK(ColorOf(out) == ColorDepth::Basic);
    CHECK(ColorOf(err) == ColorDepth::None);
    CHECK(console.TerminalColor() == ColorDepth::Indexed);

    console.Out() << Styled{ "x", styles::Error };
    console.Err() << Styled{ "x", styles::Error };
    CHECK(out.str() == "\x1b[1;31mx\x1b[0m");
    CHECK(err.str() == "x");
}

TEST_CASE("Color policies always and never ignore whether the streams are terminals")
{
    std::ostringstream out;
    std::ostringstream err;
    Console console(out, err);
    console.SetColorPolicy(ColorPolicy::Always);
    CHECK(ColorOf(out) != ColorDepth::None);
    CHECK(ColorOf(err) != ColorDepth::None);
    console.SetColorPolicy(ColorPolicy::Never);
    CHECK(ColorOf(out) == ColorDepth::None);
    CHECK(console.TerminalColor() == ColorDepth::None);
    console.SetColorPolicy(ColorPolicy::Auto); // string streams are not terminals
    CHECK(ColorOf(out) == ColorDepth::None);
}
