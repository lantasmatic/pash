#include "ShellTest.h"

#include "Shell.h"
#include "builtins/Banner.h"

#include "console/FakeTerminal.h"

#include <pash/sdk/Version.h>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;
using pash::console::test::FakeTerminal;

namespace banner = pash::shell::builtins::banner;

namespace
{

/**
 * @brief A real Shell with the built-ins only, over a fake terminal 50 rows tall, without colors.
 */
struct EggFixture
{
    explicit EggFixture(std::uint16_t columns = 80, bool terminal = true)
        : fake({ columns, 50 }, false, terminal), shell(fake.console)
    {
        std::vector<std::string> args = {
            "pash", "--home", home.dir.Path().string(), "--no-plugins", "--color", "never"
        };
        std::vector<char*> argv;
        for (std::string& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        REQUIRE_FALSE(shell.Initialize(static_cast<int>(args.size()), argv.data()));
        source = &AddScripted(shell.Unlock(), {}, true);
    }

    sdk::ExitCode Run(std::vector<std::string> args)
    {
        shell.GetSession().SetInteractive(false);
        return shell.GetDispatcher().Dispatch(args, DispatchMode::OneShot());
    }

    sdk::ExitCode Repl(std::string command)
    {
        shell.GetSession().SetInteractive(true);
        return shell.GetDispatcher().Dispatch(Tokenize(command, shell.GetSession().LineExpansions()),
                                              DispatchMode::Repl());
    }

    FakeTerminal& Keys()
    {
        return fake.Fake();
    }

    std::string Out() const
    {
        return fake.out.str();
    }

    std::string Err() const
    {
        return fake.err.str();
    }

    TestHome home;
    FakeConsole fake;
    Shell shell;
    ScriptedSource* source = nullptr;
};

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

std::size_t Count(const std::string& text, std::string_view part)
{
    std::size_t count = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size()))
    {
        ++count;
    }
    return count;
}

/// What each frame wrote, in order: each synchronized update.
std::vector<std::string> Frames(const std::string& output)
{
    std::vector<std::string> frames;
    constexpr std::string_view begin = "\x1b[?2026h";
    constexpr std::string_view end = "\x1b[?2026l";
    for (std::size_t at = output.find(begin); at != std::string::npos; at = output.find(begin, at))
    {
        const std::size_t stop = output.find(end, at);
        REQUIRE(stop != std::string::npos);
        frames.push_back(output.substr(at, stop + end.size() - at));
        at = stop;
    }
    return frames;
}

/// Without the SGR sequences: what is drawn where, without its colors.
std::string WithoutSgr(const std::string& bytes)
{
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        if (bytes.compare(i, 2, "\x1b[") == 0)
        {
            const std::size_t final = bytes.find_first_not_of("0123456789;", i + 2);
            if (final != std::string::npos && bytes[final] == 'm')
            {
                i = final;
                continue;
            }
        }
        text += bytes[i];
    }
    return text;
}

std::string Indent(std::size_t columns, std::string_view text)
{
    return std::string(columns, ' ') + std::string(text);
}

constexpr std::string_view kFullLogoTop =
    "          _____                    _____                    _____                    _____";
constexpr std::string_view kCompactLogoRow = R"(|  _ \ / \  / ___|| | | |)";

} // namespace

TEST_CASE("pash shows the logo full screen, centered, until a key is pressed")
{
    EggFixture f(120);
    f.Keys().recordScreens = true;
    f.Keys().Timeout().Type("q");
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);

    REQUIRE(f.Keys().screens.size() == 2);
    const console::test::Screen& after = f.Keys().screen;
    // Recorded while it waited for the key: a block of 27 rows from row 11, each line centered.
    console::test::Screen shown(120, 50);
    shown.Feed(Frames(f.Keys().output).at(0));
    CHECK(shown.Row(11) == Indent(26, "C O P Y R I G H T  (C)  2 0 2 6  T O N Y  L E W I S  &  C L A U D E"));
    CHECK(shown.Row(13) == Indent(10, kFullLogoTop));
    CHECK(shown.Row(35) == Indent(41, "T H A N K S  F O R  Y O U R  U S I N G"));
    CHECK(shown.Row(37) == Indent(55, "pash " PASH_VERSION));
    CHECK(shown.Row(49) == Indent(48, "Press any key to return."));
    CHECK(f.Keys().screens[0] == shown.Text());
    CHECK(f.Keys().screens[1] == shown.Text()); // without colors, nothing moves

    // On the alternate screen with the cursor hidden; afterwards the screen is back as it was.
    const std::string& output = f.Keys().output;
    CHECK(output.starts_with("\x1b[?1049h\x1b[?25l"));
    CHECK(output.ends_with("\x1b[?1049l\x1b[?25h"));
    CHECK_FALSE(after.AltScreen());
    CHECK_FALSE(Contains(after.Text(), "_____"));
    CHECK(f.Keys().rawDepth == 0);
    CHECK(f.Out().empty());
    CHECK(f.source->requests.empty()); // no password
}

TEST_CASE("pash shows a compact logo in a small window, with a hint to enlarge it")
{
    EggFixture f; // 80 columns: too narrow for the full logo
    f.Keys().recordScreens = true;
    f.Keys().Type("\x03"); // Ctrl+C leaves too
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);

    REQUIRE(f.Keys().screens.size() == 1);
    const std::string& screen = f.Keys().screens[0];
    CHECK(Contains(screen, "\n" + Indent(21, "Copyright (C) 2026 Tony Lewis & Claude") + "\n"));
    CHECK(Contains(screen, "\n" + Indent(27, kCompactLogoRow) + "\n"));
    CHECK(Contains(screen, "\n" + Indent(29, "Thanks for your using") + "\n"));
    CHECK(Contains(screen, "\n" + Indent(12, "Enlarge the window to at least 100x29 for the full logo.") + "\n"));
    CHECK_FALSE(Contains(screen, "_____"));
}

TEST_CASE("pash lays the logo out again when the window changes size")
{
    EggFixture f;
    f.Keys().recordScreens = true;
    f.Keys().ResizeTo({ 120, 50 }).ResizeTo({ 20, 6 }).Type("q");
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);

    REQUIRE(f.Keys().screens.size() == 3);
    CHECK(Contains(f.Keys().screens[0], std::string(kCompactLogoRow)));
    CHECK(Contains(f.Keys().screens[1], "\n" + Indent(10, kFullLogoTop) + "\n"));
    CHECK_FALSE(Contains(f.Keys().screens[1], "Enlarge the window"));
    // Too small even for the compact logo: what fits of it, the middle.
    CHECK(Contains(f.Keys().screens[2], "/ ___|"));
    CHECK_FALSE(Contains(f.Keys().screens[2], "_____"));
    // Each new size clears the screen and draws it all.
    CHECK(Count(f.Keys().output, "\x1b[2J") >= 3);
}

TEST_CASE("with colors, pash moves the gradient every frame and redraws only the colors")
{
    EggFixture f(120);
    f.fake.console.SetColors(console::ColorDepth::None, console::ColorDepth::None, console::ColorDepth::TrueColor);
    f.Keys().recordScreens = true;
    f.Keys().Timeout().Timeout().Type("q");
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);

    const std::vector<std::string> frames = Frames(f.Keys().output);
    REQUIRE(frames.size() == 3);
    CHECK(Contains(frames[0], "\x1b[2J"));
    CHECK(Contains(frames[0], "Press any key to return."));
    for (std::size_t i = 1; i < frames.size(); ++i)
    {
        CHECK_FALSE(Contains(frames[i], "\x1b[2J")); // no flicker
        CHECK_FALSE(Contains(frames[i], "Press any key"));
        CHECK(Contains(frames[i], "\x1b[38;2;"));
    }
    CHECK(frames[1] != frames[2]); // the colors moved...
    REQUIRE(f.Keys().screens.size() == 3);
    CHECK(f.Keys().screens[0] == f.Keys().screens[2]); // ...and nothing else
    CHECK(Contains(f.Keys().output, "\x1b[0m\x1b[2J\x1b[?1049l"));
}

TEST_CASE("without colors, pash draws once")
{
    EggFixture f(120);
    f.Keys().Timeout().Timeout().Type("q");
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);
    CHECK(Frames(f.Keys().output).size() == 1);
    CHECK_FALSE(Contains(f.Keys().output, "\x1b[38;2;"));
    CHECK_FALSE(Contains(f.Keys().output, "\x1b[2m"));
}

TEST_CASE("pash prints the logo as plain lines on a terminal without escape sequences")
{
    EggFixture f;
    f.Keys().vt = false;
    f.Keys().Type("q"); // never read
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Keys().output, "\x1b"));
    CHECK(Contains(f.Keys().output, "\r\n" + Indent(27, kCompactLogoRow) + "\r\n"));
    CHECK(f.Keys().cursors.empty()); // returned without waiting for a key
}

TEST_CASE("pash needs a terminal, and leaves when the terminal closes")
{
    EggFixture without(80, false);
    CHECK(without.Run({ "pash" }) == sdk::ExitCode::NeedsInteraction);
    CHECK(Contains(without.Err(), "needs a terminal"));

    EggFixture f; // no keys: the input has ended
    CHECK(f.Run({ "pash" }) == sdk::ExitCode::Ok);
    CHECK(f.Repl("pash") == sdk::ExitCode::Ok);
}

TEST_CASE("pash is a hidden built-in: not in help, and no plugin of its own")
{
    EggFixture f;
    CHECK(f.Run({ "help" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Contains(f.Out(), "  pash"));
    CHECK(f.Run({ "help", "pash" }) == sdk::ExitCode::Usage);
    CHECK(Contains(f.Err(), "unknown command 'pash'"));

    const RegisteredCommand* pash = f.shell.Registry().Find("pash");
    REQUIRE(pash);
    CHECK(pash->builtin);
    CHECK(pash->hidden);
    CHECK(pash->plugin == "builtins");
}

TEST_CASE("the banner shows the full logo only where it fits with its hint")
{
    CHECK(banner::FullSize() == console::TerminalSize{ 100, 29 });
    CHECK(banner::Choose({ 100, 29 }) == banner::Variant::Full);
    CHECK(banner::Choose({ 99, 29 }) == banner::Variant::Compact);
    CHECK(banner::Choose({ 100, 28 }) == banner::Variant::Compact);
}

TEST_CASE("a frame of the banner moves only the colors, round the rainbow in 100 frames")
{
    using console::ColorDepth;
    const console::TerminalSize size{ 120, 50 };
    const std::string a = banner::Frame(size, 0, ColorDepth::TrueColor, false);
    const std::string b = banner::Frame(size, 1, ColorDepth::TrueColor, false);
    CHECK(a != b);
    CHECK(WithoutSgr(a) == WithoutSgr(b));
    CHECK(banner::Frame(size, 100, ColorDepth::TrueColor, false) == a);

    // Fewer colors are approximated; none draws once, and nothing after.
    CHECK(Contains(banner::Frame(size, 0, ColorDepth::Indexed, false), "\x1b[38;5;"));
    CHECK_FALSE(Contains(banner::Frame(size, 0, ColorDepth::Basic, false), "\x1b[38;"));
    CHECK(banner::Frame(size, 1, ColorDepth::None, false) == "\x1b[?2026h\x1b[?2026l");
    const std::string plain = banner::Frame(size, 0, ColorDepth::None, true);
    CHECK(plain.starts_with("\x1b[?2026h\x1b[H\x1b[2J"));
    CHECK(WithoutSgr(plain) == plain);
}

TEST_CASE("the start-up banner puts the info beside the compact logo, or below it in a narrow window")
{
    using console::ColorDepth;
    banner::PreambleInfo info;
    info.home = "/home/tony/.pash";
    info.homeSource = "default";
    info.plugins = 12;

    const std::string wide = banner::Preamble(info, { 100, 30 }, ColorDepth::None);
    CHECK(WithoutSgr(wide) == wide);
    CHECK(Contains(wide, "  ____   _    ____  _   _     pash " PASH_VERSION "\r\n"));
    CHECK(Contains(wide, "|  __/ ___ \\ ___) |  _  |    plugins  12 loaded\r\n"));
    CHECK(Contains(wide, "home     /home/tony/.pash (default)\r\n"));
    CHECK(Contains(wide, PASH_COPYRIGHT));
    CHECK(wide.ends_with("\r\n Type 'help' for commands, Tab to complete, Ctrl-D to exit.\r\n\r\n"));

    const std::string narrow = banner::Preamble(info, { 40, 30 }, ColorDepth::None);
    CHECK(Contains(narrow, " |_| /_/   \\_\\____/|_| |_|\r\n\r\n pash " PASH_VERSION "\r\n"));

    info.pluginProblems = 2;
    CHECK(Contains(banner::Preamble(info, { 100, 30 }, ColorDepth::None), "12 loaded, 2 not: see 'plugins'"));
}

TEST_CASE("the start-up banner colors the logo in a rainbow and escapes the data home")
{
    using console::ColorDepth;
    banner::PreambleInfo info;
    info.home = "/tmp/\x1b]52;c;x\x07";
    const std::string colored = banner::Preamble(info, { 100, 30 }, ColorDepth::TrueColor);
    CHECK(Contains(colored, "\x1b[38;2;"));
    CHECK(WithoutSgr(colored) == banner::Preamble(info, { 100, 30 }, ColorDepth::None));
    CHECK_FALSE(Contains(colored, "\x1b]"));
    CHECK(Contains(colored, "/tmp/^[]52;c;x^G"));
}
