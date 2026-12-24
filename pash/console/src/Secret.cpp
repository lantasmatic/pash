#include "pash/console/Secret.h"

#include "pash/console/ConsoleIO.h"
#include "pash/console/Error.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "ConsoleAccess.h"
#include "Wipe.h"

#include <string>

namespace pash::console
{

SecretSink::~SecretSink() = default;

std::string_view Mask(std::string_view value) noexcept
{
    return value.empty() ? std::string_view{} : std::string_view("******");
}

bool SecretsEqual(std::string_view lhs, std::string_view rhs) noexcept
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }
    unsigned char difference = 0;
    for (std::size_t i = 0; i < lhs.size(); ++i)
    {
        difference |= static_cast<unsigned char>(lhs[i] ^ rhs[i]);
    }
    return difference == 0;
}

void Reveal(Console& console, std::string_view label, std::string_view secret, const RevealOptions& options)
{
    Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        const std::string_view reason = TerminalUnavailableReason();
        throw reason.empty() ? NoTerminalError() : NoTerminalError(std::string(reason));
    }
    const detail::StatusPause pause(console);
    const ColorDepth color = console.TerminalColor();

    std::string screen;
    if (terminal->SupportsVt())
    {
        // The alternate screen keeps the secret out of the scrollback; leaving it restores the screen.
        screen += "\x1b[?1049h\x1b[H\x1b[2J";
    }
    screen += Paint(EscapeControls(label), styles::Strong, color);
    screen += "\r\n\r\n  ";
    std::string shown = EscapeControls(secret);
    screen += shown;
    detail::WipeString(shown);
    screen += "\r\n\r\n";
    screen += Paint(EscapeControls(options.hint), styles::Muted, color);
    if (!terminal->SupportsVt())
    {
        screen += "\r\n";
    }

    const RawMode raw(*terminal, RawKind::Editor);
    terminal->Write(screen);
    detail::WipeString(screen);
    for (;;)
    {
        std::optional<KeyEvent> key = terminal->ReadKey(options.timeout);
        if (key && (key->key == Key::Resize || key->key == Key::Resume))
        {
            continue;
        }
        if (key)
        {
            detail::WipeString(key->text);
        }
        break;
    }
    if (terminal->SupportsVt())
    {
        terminal->Write("\x1b[2J\x1b[?1049l");
    }
}

} // namespace pash::console
