#include <pash/console/Style.h>

#include <doctest/doctest.h>

#include <sstream>

using namespace pash::console;

TEST_CASE("Sgr builds attribute and color codes")
{
    CHECK(Sgr(Style().Bold().Fg(color::Red), ColorDepth::Basic) == "\x1b[1;31m");
    CHECK(Sgr(Style().Fg(color::BrightBlue).Bg(color::White), ColorDepth::Basic) == "\x1b[94;47m");
    CHECK(Sgr(Style().Bg(color::BrightBlack), ColorDepth::Basic) == "\x1b[100m");
    CHECK(Sgr(Style().Dim().Italic().Underline().Reverse(), ColorDepth::Basic) == "\x1b[2;3;4;7m");
    CHECK(Sgr(Style(), ColorDepth::TrueColor).empty());
    CHECK(Sgr(Style().Bold(), ColorDepth::None).empty());
}

TEST_CASE("Colors are approximated by what the stream can show")
{
    const Style red = Style().Fg(Color::Rgb(255, 0, 0));
    CHECK(Sgr(red, ColorDepth::TrueColor) == "\x1b[38;2;255;0;0m");
    CHECK(Sgr(red, ColorDepth::Indexed) == "\x1b[38;5;196m");
    CHECK(Sgr(red, ColorDepth::Basic) == "\x1b[91m");

    const Style gray = Style().Bg(Color::Rgb(128, 128, 128));
    CHECK(Sgr(gray, ColorDepth::Indexed) == "\x1b[48;5;244m");

    CHECK(Sgr(Style().Fg(Color::Indexed(3)), ColorDepth::Basic) == "\x1b[33m");
    CHECK(Sgr(Style().Fg(Color::Indexed(196)), ColorDepth::Basic) == "\x1b[91m");
    CHECK(Sgr(Style().Fg(Color::Indexed(208)), ColorDepth::Indexed) == "\x1b[38;5;208m");
}

TEST_CASE("ResolveColor follows the policy, the terminal and the environment")
{
    CHECK(ResolveColor(ColorPolicy::Never, true, "xterm", "", "") == ColorDepth::None);
    CHECK(ResolveColor(ColorPolicy::Auto, false, "xterm", "", "") == ColorDepth::None);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "xterm", "", "") == ColorDepth::Basic);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "", "", "") == ColorDepth::Basic);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "xterm", "", "1") == ColorDepth::None);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "dumb", "", "") == ColorDepth::None);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "xterm-256color", "", "") == ColorDepth::Indexed);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "xterm-256color", "truecolor", "") == ColorDepth::TrueColor);
    CHECK(ResolveColor(ColorPolicy::Auto, true, "xterm-direct", "", "") == ColorDepth::TrueColor);
    CHECK(ResolveColor(ColorPolicy::Always, false, "xterm", "", "") == ColorDepth::Basic);
    CHECK(ResolveColor(ColorPolicy::Always, false, "dumb", "", "1") == ColorDepth::Basic);
}

TEST_CASE("Styled text is plain unless the stream has color")
{
    std::ostringstream stream;
    CHECK(ColorOf(stream) == ColorDepth::None);
    stream << Styled{ "x", styles::Error };
    CHECK(stream.str() == "x");

    EnableColor(stream, ColorDepth::Basic);
    CHECK(ColorOf(stream) == ColorDepth::Basic);
    stream.str("");
    stream << Styled{ "x", styles::Error } << Styled{ "y", Style() };
    CHECK(stream.str() == "\x1b[1;31mx\x1b[0my");

    EnableColor(stream, ColorDepth::None);
    stream.str("");
    stream << Styled{ "x", styles::Error };
    CHECK(stream.str() == "x");
}

TEST_CASE("Paint wraps text in a style and a reset")
{
    CHECK(Paint("x", styles::Success, ColorDepth::Basic) == "\x1b[1;32mx\x1b[0m");
    CHECK(Paint("x", Style(), ColorDepth::Basic) == "x");
    CHECK(Paint("x", styles::Success, ColorDepth::None) == "x");
}

TEST_CASE("LinkedText restores surrounding styles and leaves plain output alone")
{
    CHECK(styles::Link == Style().Fg(color::BrightBlue).Underline());
    constexpr std::string_view text = "See https://one.org, <http://two.org>.";
    std::ostringstream out;
    out << LinkedText{ text, styles::Strong };
    CHECK(out.str() == text);
    out.str("");
    constexpr auto depth = ColorDepth::Basic;
    EnableColor(out, depth);
    out << LinkedText{ text, styles::Strong };
    CHECK(out.str() == Paint("See ", styles::Strong, depth) + Paint("https://one.org", styles::Link, depth) +
                           Paint(", <", styles::Strong, depth) + Paint("http://two.org", styles::Link, depth) +
                           Paint(">.", styles::Strong, depth));
}
