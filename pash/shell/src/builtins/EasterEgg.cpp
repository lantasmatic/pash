// pash: the easter egg of PassBashPro, the PassBash logo, now centered full screen in a moving rainbow until a key is
// pressed (ARCHITECTURE.md §12.1). Hidden from `help`.

#include "builtins/Banner.h"
#include "builtins/Commands.h"

#include <pash/console/ConsoleIO.h>
#include <pash/console/Terminal.h>
#include <pash/sdk/sdk.h>

#include <chrono>
#include <cstddef>
#include <optional>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

/// 25 frames a second: smooth, and little to write for a slow terminal.
constexpr std::chrono::milliseconds kFrameTime{ 40 };

/**
 * @brief The terminal's alternate screen, with the cursor hidden, for the lifetime of a scope. Leaving it brings
 * back what was on the screen before.
 */
class FullScreen
{
public:
    explicit FullScreen(console::Terminal& terminal) : _terminal(terminal)
    {
        _terminal.Write("\x1b[?1049h");
        _terminal.SetCursorVisible(false);
    }

    ~FullScreen()
    {
        try
        {
            _terminal.Write("\x1b[0m\x1b[2J\x1b[?1049l");
            _terminal.SetCursorVisible(true);
        }
        catch (...)
        {
            // Nothing more to do for a terminal that cannot be written to.
        }
    }

    FullScreen(const FullScreen&) = delete;
    FullScreen& operator=(const FullScreen&) = delete;

private:
    console::Terminal& _terminal;
};

} // namespace

PashCommand::PashCommand()
    : BuiltinCommand("pash", category::Shell, "Show the PassBash logo, animated, until a key is pressed", {},
                     sdk::Access::None, sdk::CommandFlag::Hidden | sdk::CommandFlag::Interactive)
{
}

ExitCode PashCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    console::Console& console = ctx.GetConsole();
    console::Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        throw sdk::Error(ExitCode::NeedsInteraction, "needs a terminal", "run it from a terminal");
    }
    if (!terminal->SupportsVt())
    {
        // No cursor movement, so no full screen and no animation: the logo as PassBashPro showed it.
        terminal->Write(banner::PlainText(terminal->Size()));
        return ExitCode::Ok;
    }

    const console::ColorDepth depth = console.TerminalColor();
    const bool animate = depth != console::ColorDepth::None;
    const console::RawMode raw(*terminal);
    const FullScreen screen(*terminal);

    console::TerminalSize size = terminal->Size();
    std::size_t frame = 0;
    bool full = true;
    for (;;)
    {
        terminal->Write(banner::Frame(size, frame, depth, full));
        full = false;

        // Without colors nothing moves: only a key or a new size draws again.
        std::optional<console::KeyEvent> key;
        do
        {
            key = terminal->ReadKey(animate ? std::optional(kFrameTime) : std::nullopt);
        } while (!key && !animate);

        if (!key)
        {
            ++frame;
        }
        else if (key->key == console::Key::Resize || key->key == console::Key::Resume)
        {
            size = terminal->Size();
            full = true;
        }
        else
        {
            return ExitCode::Ok; // any key, or the terminal closed
        }
    }
}

} // namespace pash::shell::builtins
