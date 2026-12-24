#include "pash/console/Progress.h"

#include "pash/console/ConsoleIO.h"
#include "pash/console/Style.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "ConsoleAccess.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <ostream>
#include <thread>

namespace pash::console
{

namespace
{

constexpr std::string_view kClearLine = "\r\x1b[K";

constexpr std::string_view kUnicodeFrames[] = { "\xE2\xA0\x8B", "\xE2\xA0\x99", "\xE2\xA0\xB9", "\xE2\xA0\xB8",
                                                "\xE2\xA0\xBC", "\xE2\xA0\xB4", "\xE2\xA0\xA6", "\xE2\xA0\xA7",
                                                "\xE2\xA0\x87", "\xE2\xA0\x8F" }; // braille ⠋⠙⠹⠸⠼⠴⠦⠧⠇⠏
constexpr std::string_view kAsciiFrames[] = { "|", "/", "-", "\\" };

// Eighths of a cell, for the end of the bar: ▏▎▍▌▋▊▉
constexpr std::string_view kPartialBlocks[] = {
    "", "\xE2\x96\x8F", "\xE2\x96\x8E", "\xE2\x96\x8D", "\xE2\x96\x8C", "\xE2\x96\x8B", "\xE2\x96\x8A", "\xE2\x96\x89"
};
constexpr std::string_view kFullBlock = "\xE2\x96\x88"; // █

// The terminal to draw on, if stderr is one and it understands escape sequences.
Terminal* StatusTerminal(Console& console)
{
    if (!console.ErrIsTerminal())
    {
        return nullptr;
    }
    Terminal* terminal = console.GetTerminal();
    return terminal && terminal->SupportsVt() ? terminal : nullptr;
}

// Leave the last column free, so a full line never makes the terminal wrap.
std::size_t UsableColumns(Terminal& terminal)
{
    const std::size_t columns = terminal.Size().columns;
    return columns > 1 ? columns - 1 : 1;
}

} // namespace

// ---------- Spinner

struct Spinner::Impl final : detail::StatusWidget
{
    Impl(Console& console, std::string message, SpinnerOptions options)
        : console(console), message(std::move(message)), options(options), color(console.TerminalColor()),
          unicode(console.Unicode())
    {
        Terminal* candidate = StatusTerminal(console);
        if (candidate && detail::ConsoleAccess::SetStatus(console, this))
        {
            terminal = candidate;
            console.Flush();
            terminal->SetCursorVisible(false);
            thread = std::thread([this] { Loop(); });
        }
    }

    ~Impl()
    {
        Finish({}, {}, {});
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    void Loop()
    {
        std::unique_lock lock(mutex);
        while (!stopping)
        {
            if (!hidden)
            {
                DrawLocked();
            }
            wake.wait_for(lock, options.interval, [this] { return stopping; });
            ++frame;
        }
    }

    std::string_view Glyph() const noexcept
    {
        return unicode ? kUnicodeFrames[frame % std::size(kUnicodeFrames)]
                       : kAsciiFrames[frame % std::size(kAsciiFrames)];
    }

    void DrawLocked()
    {
        const std::size_t columns = UsableColumns(*terminal);
        std::string line(kClearLine);
        line += Paint(Glyph(), styles::Hint, color);
        if (columns > 2)
        {
            line += ' ';
            const std::string text = EscapeControls(message);
            line += FitWidth(text, columns - 2);
        }
        terminal->Write(line);
    }

    void Hide() noexcept override
    {
        try
        {
            const std::lock_guard lock(mutex);
            hidden = true;
            terminal->Write(kClearLine);
            terminal->SetCursorVisible(true);
        }
        catch (...)
        {
        }
    }

    void Show() noexcept override
    {
        try
        {
            const std::lock_guard lock(mutex);
            hidden = false;
            terminal->SetCursorVisible(false);
            DrawLocked();
        }
        catch (...)
        {
        }
    }

    void Println(std::string_view line)
    {
        if (!terminal)
        {
            console.Err() << line << '\n';
            return;
        }
        const std::lock_guard lock(mutex);
        terminal->Write(std::string(kClearLine) + std::string(line) + "\r\n");
        if (!hidden)
        {
            DrawLocked();
        }
    }

    void Finish(std::string_view glyph, const Style& style, std::string_view text)
    {
        if (finished)
        {
            return;
        }
        finished = true;
        if (!terminal)
        {
            if (!text.empty())
            {
                console.Err() << text << '\n';
            }
            return;
        }
        {
            const std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        thread.join();

        std::string line(kClearLine);
        if (!text.empty())
        {
            line += Paint(glyph, style, color);
            line += ' ';
            line += text;
            line += "\r\n";
        }
        terminal->Write(line);
        terminal->SetCursorVisible(true);
        detail::ConsoleAccess::ClearStatus(console, this);
        terminal = nullptr;
    }

    Console& console;
    std::string message;
    SpinnerOptions options;
    ColorDepth color;
    bool unicode;
    Terminal* terminal = nullptr;
    std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    std::size_t frame = 0;
    bool stopping = false;
    bool hidden = false;
    bool finished = false;
};

Spinner::Spinner(Console& console, std::string message, SpinnerOptions options)
    : _impl(std::make_unique<Impl>(console, std::move(message), options))
{
}

Spinner::~Spinner() = default;

void Spinner::SetMessage(std::string message)
{
    const std::lock_guard lock(_impl->mutex);
    _impl->message = std::move(message);
}

void Spinner::Println(std::string_view line)
{
    _impl->Println(line);
}

void Spinner::Succeed(std::string_view text)
{
    _impl->Finish(_impl->unicode ? "\xE2\x9C\x94" : "+", styles::Success, text); // ✔
}

void Spinner::Fail(std::string_view text)
{
    _impl->Finish(_impl->unicode ? "\xE2\x9C\x98" : "x", styles::Error, text); // ✘
}

void Spinner::Stop()
{
    _impl->Finish({}, {}, {});
}

bool Spinner::Active() const noexcept
{
    return _impl->terminal != nullptr;
}

// ---------- ProgressBar

struct ProgressBar::Impl final : detail::StatusWidget
{
    Impl(Console& console, std::string label, std::uint64_t total, ProgressOptions options)
        : console(console), label(std::move(label)), total(total), options(options), color(console.TerminalColor()),
          unicode(console.Unicode())
    {
        Terminal* candidate = StatusTerminal(console);
        if (candidate && detail::ConsoleAccess::SetStatus(console, this))
        {
            terminal = candidate;
            console.Flush();
            terminal->SetCursorVisible(false);
            Draw(true);
        }
    }

    ~Impl()
    {
        Finish({});
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    std::string Render() const
    {
        const std::size_t columns = UsableColumns(*terminal);
        const std::uint64_t shown = std::min(done, total);
        const unsigned percent = total == 0 ? 100u : static_cast<unsigned>(shown * 100 / total);
        std::string percentText = std::to_string(percent) + "%";
        percentText.insert(0, 4 - std::min<std::size_t>(4, percentText.size()), ' ');

        std::string name = EscapeControls(label);
        const std::size_t fixed = 2 + 1 + percentText.size(); // "[", "]", " ", "100%"
        std::size_t bar = columns > fixed ? columns - fixed : 0;
        if (!name.empty())
        {
            const std::size_t nameWidth = DisplayWidth(name) + 1;
            if (bar >= nameWidth + 10)
            {
                bar -= nameWidth;
            }
            else
            {
                name.clear(); // too narrow: the bar matters more than the label
            }
        }
        bar = std::min(bar, options.maxBarWidth);

        std::string line(kClearLine);
        if (!name.empty())
        {
            line += name;
            line += ' ';
        }
        if (bar >= 3)
        {
            std::string cells;
            const std::uint64_t eighths = total == 0 ? bar * 8 : shown * bar * 8 / total;
            const std::size_t full = static_cast<std::size_t>(eighths / 8);
            std::size_t used = full;
            if (unicode)
            {
                for (std::size_t i = 0; i < full; ++i)
                {
                    cells += kFullBlock;
                }
                if (full < bar && eighths % 8 != 0)
                {
                    cells += kPartialBlocks[eighths % 8];
                    ++used;
                }
            }
            else
            {
                cells.append(full, '#');
            }
            line += '[';
            line += Paint(cells, styles::Hint, color);
            line.append(bar - used, unicode ? ' ' : '-');
            line += "] ";
        }
        line += percentText;
        return line;
    }

    void Draw(bool force)
    {
        if (!terminal || hidden)
        {
            return;
        }
        std::string line = Render();
        if (force || line != last)
        {
            terminal->Write(line);
            last = std::move(line);
        }
    }

    void Hide() noexcept override
    {
        try
        {
            hidden = true;
            terminal->Write(kClearLine);
            terminal->SetCursorVisible(true);
        }
        catch (...)
        {
        }
    }

    void Show() noexcept override
    {
        try
        {
            hidden = false;
            terminal->SetCursorVisible(false);
            Draw(true);
        }
        catch (...)
        {
        }
    }

    void Finish(std::string_view text)
    {
        if (finished)
        {
            return;
        }
        finished = true;
        if (!terminal)
        {
            if (!text.empty())
            {
                console.Err() << text << '\n';
            }
            return;
        }
        std::string line(kClearLine);
        if (!text.empty())
        {
            line += text;
            line += "\r\n";
        }
        terminal->Write(line);
        terminal->SetCursorVisible(true);
        detail::ConsoleAccess::ClearStatus(console, this);
        terminal = nullptr;
    }

    Console& console;
    std::string label;
    std::uint64_t total;
    std::uint64_t done = 0;
    ProgressOptions options;
    ColorDepth color;
    bool unicode;
    Terminal* terminal = nullptr;
    std::string last;
    bool hidden = false;
    bool finished = false;
};

ProgressBar::ProgressBar(Console& console, std::string label, std::uint64_t total, ProgressOptions options)
    : _impl(std::make_unique<Impl>(console, std::move(label), total, options))
{
}

ProgressBar::~ProgressBar() = default;

void ProgressBar::Update(std::uint64_t done)
{
    _impl->done = done;
    _impl->Draw(false);
}

void ProgressBar::Advance(std::uint64_t amount)
{
    _impl->done += amount;
    _impl->Draw(false);
}

void ProgressBar::SetLabel(std::string label)
{
    _impl->label = std::move(label);
    _impl->Draw(false);
}

void ProgressBar::SetTotal(std::uint64_t total)
{
    _impl->total = total;
    _impl->Draw(false);
}

void ProgressBar::Finish(std::string_view text)
{
    _impl->Finish(text);
}

bool ProgressBar::Active() const noexcept
{
    return _impl->terminal != nullptr;
}

} // namespace pash::console
