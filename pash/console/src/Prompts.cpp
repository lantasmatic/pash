#include "pash/console/Prompts.h"

#include "pash/console/Console.h"
#include "pash/console/Error.h"
#include "pash/console/LineEditor.h"
#include "pash/console/Secret.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "ConsoleAccess.h"
#include "Renderer.h"
#include "Wipe.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace pash::console
{

namespace
{

// A sink over a plain string, for the plain-line fallbacks of non-secret prompts.
class StringSink final : public SecretSink
{
public:
    ~StringSink() override
    {
        detail::WipeString(text);
    }

    void Append(std::string_view more) override
    {
        text.append(more);
    }

    void Truncate(std::size_t size) noexcept override
    {
        if (size < text.size())
        {
            text.resize(size);
        }
    }

    void Clear() noexcept override
    {
        detail::WipeString(text);
    }

    std::string_view View() const noexcept override
    {
        return text;
    }

    std::string text;
};

Terminal& RequireTerminal(Console& console)
{
    Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        const std::string_view reason = TerminalUnavailableReason();
        throw reason.empty() ? NoTerminalError() : NoTerminalError(std::string(reason));
    }
    return *terminal;
}

// Split a prompt into the lines written once and the last line, drawn in the frame.
std::pair<std::string_view, std::string_view> SplitPrompt(std::string_view prompt) noexcept
{
    const std::size_t newline = prompt.rfind('\n');
    if (newline == std::string_view::npos)
    {
        return { {}, prompt };
    }
    return { prompt.substr(0, newline + 1), prompt.substr(newline + 1) };
}

// Read a plain line on a terminal without escape sequences.
std::string CookedLine(Terminal& terminal, std::string_view prompt)
{
    terminal.Write(StripEscapes(prompt));
    StringSink sink;
    if (!terminal.ReadCookedLine(true, sink))
    {
        throw InterruptedError();
    }
    return std::move(sink.text);
}

void RemoveLastCharacter(SecretSink& sink) noexcept
{
    const std::string_view text = sink.View();
    if (text.empty())
    {
        return;
    }
    std::size_t start = text.size() - 1;
    while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80)
    {
        --start;
    }
    sink.Truncate(start);
}

std::size_t CountCodepoints(std::string_view text) noexcept
{
    std::size_t count = 0;
    for (const char c : text)
    {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
        {
            ++count;
        }
    }
    return count;
}

bool IsPlainChar(const KeyEvent& key, char32_t c) noexcept
{
    return key.key == Key::Char && key.modifiers == Modifier::None && key.codepoint == c;
}

} // namespace

std::string ReadLine(Console& console, std::string_view prompt, std::string_view initial)
{
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    if (!terminal.SupportsVt())
    {
        return CookedLine(terminal, prompt);
    }
    LineEditor editor(&terminal, std::cin);
    editor.SetColor(console.TerminalColor());
    ReadOptions options;
    options.initial = initial;
    options.useHistory = false;
    ReadResult result = editor.ReadLine(prompt, options);
    if (result.status != ReadStatus::Line)
    {
        throw InterruptedError();
    }
    return std::move(result.text);
}

void ReadSecret(Console& console, std::string_view prompt, SecretSink& out, const SecretOptions& options)
{
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    out.Clear();

    if (!terminal.SupportsVt())
    {
        terminal.Write(StripEscapes(prompt));
        if (!terminal.ReadCookedLine(false, out))
        {
            out.Clear();
            throw InterruptedError();
        }
        return;
    }

    const ColorDepth color = console.TerminalColor();
    const auto [prefix, line] = SplitPrompt(prompt);
    const RawMode raw(terminal, RawKind::Secret);
    detail::Renderer renderer(terminal, color);
    TerminalSize size = terminal.Size();
    renderer.Begin(size, prefix, true);

    const auto draw = [&] {
        detail::FrameLayout layout(size.columns, color);
        layout.AddRaw(line);
        if (options.mask != 0)
        {
            std::string masks;
            for (std::size_t i = CountCodepoints(out.View()); i > 0; --i)
            {
                AppendUtf8(masks, options.mask);
            }
            layout.AddText(masks, {}, detail::FrameLayout::kUntracked);
        }
        renderer.Draw(layout.Finish(), size);
    };

    try
    {
        draw();
        for (;;)
        {
            std::optional<KeyEvent> key = terminal.ReadKey(std::nullopt);
            if (!key)
            {
                continue;
            }
            const detail::ScopedWipe wipeText(key->text);
            switch (key->key)
            {
            case Key::Closed:
                renderer.Finish();
                throw InterruptedError();
            case Key::Resize:
                size = terminal.Size();
                renderer.Resized(size);
                break;
            case Key::Resume:
                size = terminal.Size();
                renderer.Begin(size, prefix, true);
                break;
            case Key::Enter:
                renderer.Finish();
                return;
            case Key::Backspace:
                RemoveLastCharacter(out); // both DEL and ^H: one character, never a word
                break;
            case Key::Paste: {
                std::string_view text = key->text;
                if (!text.empty() && text.back() == '\n')
                {
                    text.remove_suffix(1);
                }
                if (text.find('\n') == std::string_view::npos)
                {
                    out.Append(text); // several lines cannot be one secret: ignored
                }
                break;
            }
            case Key::Char:
                if (key->modifiers == Modifier::None || key->modifiers == Modifier::Shift)
                {
                    char bytes[4];
                    const std::size_t length = EncodeUtf8(key->codepoint, bytes);
                    out.Append(std::string_view(bytes, length));
                    detail::Wipe(bytes, sizeof(bytes));
                    key->codepoint = 0;
                }
                else if (key->IsCtrl('c'))
                {
                    renderer.Finish("^C");
                    throw InterruptedError();
                }
                else if (key->IsCtrl('d'))
                {
                    if (out.Empty())
                    {
                        renderer.Finish();
                        throw InterruptedError();
                    }
                }
                else if (key->IsCtrl('u'))
                {
                    out.Clear();
                }
                else if (key->IsCtrl('z') && terminal.CanSuspend())
                {
                    renderer.Finish();
                    terminal.Suspend();
                    size = terminal.Size();
                    renderer.Begin(size, prefix, true);
                }
                break;
            default:
                break;
            }
            draw();
        }
    }
    catch (...)
    {
        out.Clear();
        throw;
    }
}

void ReadSecretConfirmed(Console& console, std::string_view prompt, std::string_view confirmPrompt, SecretSink& out,
                         SecretSink& scratch, int attempts, const SecretOptions& options)
{
    for (int attempt = 1;; ++attempt)
    {
        ReadSecret(console, prompt, out, options);
        try
        {
            ReadSecret(console, confirmPrompt, scratch, options);
        }
        catch (...)
        {
            out.Clear();
            scratch.Clear();
            throw;
        }
        const bool same = SecretsEqual(out.View(), scratch.View());
        scratch.Clear();
        if (same)
        {
            return;
        }
        out.Clear();
        if (attempt >= attempts)
        {
            throw Error("the two entries do not match");
        }
        RequireTerminal(console).Write(
            Paint("The entries do not match, try again.", styles::Warning, console.TerminalColor()) + "\r\n");
    }
}

bool Confirm(Console& console, std::string_view question, bool defaultAnswer)
{
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    const std::string prompt = std::string(question) + (defaultAnswer ? " [Y/n] " : " [y/N] ");

    if (!terminal.SupportsVt())
    {
        for (;;)
        {
            std::string answer = CookedLine(terminal, prompt);
            std::transform(answer.begin(), answer.end(), answer.begin(),
                           [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
            if (answer.empty())
            {
                return defaultAnswer;
            }
            if (answer == "y" || answer == "yes")
            {
                return true;
            }
            if (answer == "n" || answer == "no")
            {
                return false;
            }
        }
    }

    const ColorDepth color = console.TerminalColor();
    const auto [prefix, line] = SplitPrompt(prompt);
    const RawMode raw(terminal, RawKind::Editor);
    detail::Renderer renderer(terminal, color);
    TerminalSize size = terminal.Size();
    renderer.Begin(size, prefix, true);

    const auto draw = [&](std::string_view answer) {
        detail::FrameLayout layout(size.columns, color);
        layout.AddRaw(line);
        layout.AddText(answer, styles::Strong, detail::FrameLayout::kUntracked);
        renderer.Draw(layout.Finish(), size);
    };

    draw({});
    for (;;)
    {
        const std::optional<KeyEvent> key = terminal.ReadKey(std::nullopt);
        if (!key)
        {
            continue;
        }
        std::optional<bool> answer;
        if (key->key == Key::Closed || key->IsCtrl('c') || key->IsCtrl('d'))
        {
            renderer.Finish(key->IsCtrl('c') ? "^C" : "");
            throw InterruptedError();
        }
        if (key->key == Key::Resize)
        {
            size = terminal.Size();
            renderer.Resized(size);
            draw({});
            continue;
        }
        if (key->key == Key::Enter)
        {
            answer = defaultAnswer;
        }
        else if (IsPlainChar(*key, 'y') || IsPlainChar(*key, 'Y'))
        {
            answer = true;
        }
        else if (IsPlainChar(*key, 'n') || IsPlainChar(*key, 'N'))
        {
            answer = false;
        }
        if (answer)
        {
            draw(*answer ? "yes" : "no");
            renderer.Finish();
            return *answer;
        }
    }
}

std::size_t Choose(Console& console, std::string_view question, std::span<const std::string> options,
                   std::size_t initial)
{
    if (options.empty())
    {
        throw Error("nothing to choose from");
    }
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    const std::size_t count = options.size();

    if (!terminal.SupportsVt())
    {
        std::string list = StripEscapes(question) + "\r\n";
        for (std::size_t i = 0; i < count; ++i)
        {
            list += "  " + std::to_string(i + 1) + ") " + EscapeControls(options[i]) + "\r\n";
        }
        terminal.Write(list);
        const std::size_t fallback = std::min(initial, count - 1);
        for (;;)
        {
            const std::string answer = CookedLine(terminal, "Choose [" + std::to_string(fallback + 1) + "]: ");
            if (answer.empty())
            {
                return fallback;
            }
            std::size_t number = 0;
            bool digits = answer.size() <= 9;
            for (const char c : answer)
            {
                digits = digits && c >= '0' && c <= '9';
                number = number * 10 + static_cast<std::size_t>(c - '0');
            }
            if (digits && number >= 1 && number <= count)
            {
                return number - 1;
            }
        }
    }

    const ColorDepth color = console.TerminalColor();
    const auto [prefix, line] = SplitPrompt(question);
    const std::string marker = console.Unicode() ? "\xE2\x9D\xAF " : "> "; // U+276F
    const RawMode raw(terminal, RawKind::Editor);
    detail::Renderer renderer(terminal, color);
    TerminalSize size = terminal.Size();
    renderer.Begin(size, prefix, true);

    std::size_t selected = std::min(initial, count - 1);
    std::size_t top = 0;
    const auto draw = [&] {
        const std::size_t room = size.rows > 1 ? static_cast<std::size_t>(size.rows) - 1 : 1;
        const std::size_t visible = std::min(count, room);
        if (selected < top)
        {
            top = selected;
        }
        if (selected >= top + visible)
        {
            top = selected + 1 - visible;
        }
        detail::FrameLayout layout(size.columns, color);
        layout.AddRaw(line);
        for (std::size_t i = top; i < top + visible && i < count; ++i)
        {
            layout.LineBreak();
            if (i == selected)
            {
                layout.MarkCursor();
                layout.AddText(marker + EscapeControls(options[i]), styles::Selected, detail::FrameLayout::kUntracked);
            }
            else
            {
                layout.AddText("  " + EscapeControls(options[i]), {}, detail::FrameLayout::kUntracked);
            }
        }
        renderer.Draw(layout.Finish(), size);
    };

    draw();
    for (;;)
    {
        const std::optional<KeyEvent> key = terminal.ReadKey(std::nullopt);
        if (!key)
        {
            continue;
        }
        if (key->key == Key::Closed || key->IsCtrl('c') || key->IsCtrl('d'))
        {
            renderer.Finish(key->IsCtrl('c') ? "^C" : "");
            throw InterruptedError();
        }
        bool accept = false;
        if (key->key == Key::Resize)
        {
            size = terminal.Size();
            renderer.Resized(size);
        }
        else if (key->key == Key::Up || key->IsCtrl('p') || IsPlainChar(*key, 'k'))
        {
            selected = (selected + count - 1) % count;
        }
        else if (key->key == Key::Down || key->IsCtrl('n') || IsPlainChar(*key, 'j') || key->Is(Key::Tab))
        {
            selected = (selected + 1) % count;
        }
        else if (key->key == Key::Home || key->key == Key::PageUp)
        {
            selected = 0;
        }
        else if (key->key == Key::End || key->key == Key::PageDown)
        {
            selected = count - 1;
        }
        else if (key->key == Key::Enter)
        {
            accept = true;
        }
        else if (key->key == Key::Char && key->modifiers == Modifier::None && key->codepoint >= '1' &&
                 key->codepoint <= '9' && key->codepoint - '0' <= count)
        {
            selected = key->codepoint - '1';
            accept = true;
        }
        if (accept)
        {
            // Collapse the menu to one line: the question and the answer.
            renderer.Erase();
            detail::FrameLayout layout(size.columns, color);
            layout.AddRaw(line);
            layout.AddText(" " + EscapeControls(options[selected]), styles::Selected, detail::FrameLayout::kUntracked);
            renderer.Draw(layout.Finish(), size);
            renderer.Finish();
            return selected;
        }
        draw();
    }
}

std::string EditText(Console& console, std::string_view prompt, std::string_view initial)
{
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    if (!terminal.SupportsVt())
    {
        // One line at a time until the input ends (Ctrl-D).
        terminal.Write(StripEscapes(prompt) + "\r\n");
        std::string text;
        StringSink line;
        bool first = true;
        while (terminal.ReadCookedLine(true, line))
        {
            if (!first)
            {
                text += '\n';
            }
            text += line.text;
            line.Clear();
            first = false;
        }
        return text;
    }
    LineEditor editor(&terminal, std::cin);
    editor.SetColor(console.TerminalColor());
    ReadOptions options;
    options.initial = initial;
    ReadResult result = editor.ReadText(prompt, options);
    if (result.status != ReadStatus::Line)
    {
        throw InterruptedError();
    }
    return std::move(result.text);
}

void EditText(Console& console, std::string_view prompt, std::string_view initial, SecretSink& out)
{
    Terminal& terminal = RequireTerminal(console);
    const detail::StatusPause pause(console);
    out.Clear();
    if (!terminal.SupportsVt())
    {
        terminal.Write(StripEscapes(prompt) + "\r\n");
        bool first = true;
        StringSink line;
        while (terminal.ReadCookedLine(true, line))
        {
            if (!first)
            {
                out.Append("\n");
            }
            out.Append(line.text);
            line.Clear();
            first = false;
        }
        return;
    }
    LineEditor editor(&terminal, std::cin);
    editor.SetColor(console.TerminalColor());
    ReadOptions options;
    options.initial = initial;
    if (editor.ReadText(prompt, out, options) != ReadStatus::Line)
    {
        out.Clear();
        throw InterruptedError();
    }
}

} // namespace pash::console
