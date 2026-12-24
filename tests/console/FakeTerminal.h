/**
 * @file FakeTerminal.h
 * @brief A scripted terminal for the console tests: keys in, a screen out.
 */

#pragma once

#include "Screen.h"

#include <pash/console/ConsoleIO.h>
#include <pash/console/KeyDecoder.h>
#include <pash/console/Secret.h>
#include <pash/console/Terminal.h>

#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace pash::console::test
{

/**
 * @brief Replays scripted input and records what is written, on a Screen.
 * @details Input is a queue of items: bytes (decoded by a KeyDecoder, flushed at the end of each item, as if the
 * user paused), key events, timeouts and resizes. When the queue is empty, ReadKey() returns Key::Closed, so a test
 * that forgets to end its input cannot hang.
 */
class FakeTerminal final : public Terminal
{
public:
    explicit FakeTerminal(TerminalSize size = { 40, 10 }) : screen(size.columns, size.rows), _size(size)
    {
    }

    /// Bytes as a terminal would send them: "abc", "\x1b[D", "\x03".
    FakeTerminal& Type(std::string_view bytes)
    {
        _input.emplace_back(std::string(bytes));
        return *this;
    }

    FakeTerminal& Press(KeyEvent key)
    {
        _input.emplace_back(std::move(key));
        return *this;
    }

    /// ReadKey() returns nothing once, as if the timeout passed.
    FakeTerminal& Timeout()
    {
        _input.emplace_back(TimeoutMarker{});
        return *this;
    }

    /// The window changes size; ReadKey() returns Key::Resize.
    FakeTerminal& ResizeTo(TerminalSize size)
    {
        _input.emplace_back(size);
        return *this;
    }

    /// A line for ReadCookedLine().
    FakeTerminal& CookedLine(std::string line)
    {
        _cooked.push_back(std::move(line));
        return *this;
    }

    std::optional<KeyEvent> ReadKey(std::optional<std::chrono::milliseconds>) override
    {
        {
            const std::lock_guard lock(_mutex);
            cursors.push_back({ screen.CursorRow(), screen.CursorColumn() });
            if (recordScreens)
            {
                screens.push_back(screen.Text());
            }
        }
        if (auto event = _decoder.Next())
        {
            return event;
        }
        while (!_input.empty())
        {
            Item item = std::move(_input.front());
            _input.pop_front();
            if (auto* bytes = std::get_if<std::string>(&item))
            {
                _decoder.Feed(*bytes);
                _decoder.Flush();
                if (auto event = _decoder.Next())
                {
                    return event;
                }
            }
            else if (auto* key = std::get_if<KeyEvent>(&item))
            {
                return *key;
            }
            else if (std::holds_alternative<TimeoutMarker>(item))
            {
                return std::nullopt;
            }
            else if (auto* size = std::get_if<TerminalSize>(&item))
            {
                const std::lock_guard lock(_mutex);
                _size = *size;
                screen.Resize(size->columns, size->rows);
                return KeyEvent::Of(Key::Resize);
            }
        }
        return KeyEvent::Of(Key::Closed);
    }

    void Write(std::string_view bytes) override
    {
        const std::lock_guard lock(_mutex);
        output.append(bytes);
        screen.Feed(bytes);
    }

    TerminalSize Size() override
    {
        const std::lock_guard lock(_mutex);
        return _size;
    }

    void EnterRawMode(RawKind kind) override
    {
        ++rawDepth;
        rawKinds.push_back(kind);
    }

    void LeaveRawMode() noexcept override
    {
        --rawDepth;
    }

    bool ReadCookedLine(bool echo, SecretSink& into) override
    {
        cookedEcho.push_back(echo);
        if (_cooked.empty())
        {
            return false;
        }
        into.Append(_cooked.front());
        _cooked.pop_front();
        return true;
    }

    bool SupportsVt() const noexcept override
    {
        return vt;
    }

    bool CanSuspend() const noexcept override
    {
        return canSuspend;
    }

    void Suspend() override
    {
        ++suspends;
    }

    void SetCursorVisible(bool visible) override
    {
        Write(visible ? "\x1b[?25h" : "\x1b[?25l");
    }

    /// A copy of everything written so far; safe while another thread writes.
    std::string Output()
    {
        const std::lock_guard lock(_mutex);
        return output;
    }

    /// Everything written so far, then forget it.
    std::string TakeOutput()
    {
        const std::lock_guard lock(_mutex);
        return std::exchange(output, {});
    }

    std::string output;
    Screen screen;
    int rawDepth = 0;
    std::vector<RawKind> rawKinds;
    std::vector<bool> cookedEcho;
    /// Where the cursor was each time a key was read: what the user saw while typing.
    std::vector<std::pair<int, int>> cursors;
    /// With recordScreens: what the screen showed each time a key was read.
    std::vector<std::string> screens;
    bool recordScreens = false;
    int suspends = 0;
    bool vt = true;
    bool canSuspend = false;

private:
    struct TimeoutMarker
    {
    };

    using Item = std::variant<std::string, KeyEvent, TimeoutMarker, TerminalSize>;

    std::mutex _mutex;
    TerminalSize _size;
    std::deque<Item> _input;
    std::deque<std::string> _cooked;
    KeyDecoder _decoder;
};

/**
 * @brief A Console over string streams and a FakeTerminal.
 */
struct FakeConsole
{
    /**
     * @param outIsTerminal Whether Out() counts as the terminal (it is still a string stream), as when a user runs
     * pash without a pipe: commands then lay their output out for a person.
     */
    explicit FakeConsole(TerminalSize size = { 40, 10 }, bool errIsTerminal = true, bool withTerminal = true,
                         bool outIsTerminal = false)
        : console(out, err, Options(errIsTerminal, outIsTerminal), Opener(size, withTerminal, terminal))
    {
    }

    static ConsoleOptions Options(bool errIsTerminal, bool outIsTerminal = false)
    {
        ConsoleOptions options;
        options.interactive = true;
        options.outIsTerminal = outIsTerminal;
        options.errIsTerminal = errIsTerminal;
        options.unicode = true;
        return options;
    }

    static TerminalOpener Opener(TerminalSize size, bool withTerminal, FakeTerminal*& raw)
    {
        if (!withTerminal)
        {
            raw = nullptr;
            return {};
        }
        auto holder = std::make_shared<std::unique_ptr<FakeTerminal>>(std::make_unique<FakeTerminal>(size));
        raw = holder->get();
        return [holder]() -> std::unique_ptr<Terminal> { return std::move(*holder); };
    }

    FakeTerminal& Fake()
    {
        return *terminal;
    }

    std::ostringstream out;
    std::ostringstream err;
    FakeTerminal* terminal = nullptr;
    Console console;
};

/**
 * @brief A SecretSink over a plain string, for tests.
 */
class StringSecret final : public SecretSink
{
public:
    void Append(std::string_view text) override
    {
        value.append(text);
        ++appends;
    }

    void Truncate(std::size_t size) noexcept override
    {
        if (size < value.size())
        {
            value.resize(size);
        }
    }

    void Clear() noexcept override
    {
        value.clear();
        ++clears;
    }

    std::string_view View() const noexcept override
    {
        return value;
    }

    std::string value;
    int appends = 0;
    int clears = 0;
};

} // namespace pash::console::test
