#include "pash/console/ListView.h"

#include "pash/console/ConsoleIO.h"
#include "pash/console/Error.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"

#include "ConsoleAccess.h"
#include "Renderer.h"

#include <algorithm>
#include <utility>

namespace pash::console
{

namespace
{

Terminal& TerminalFor(Console& console)
{
    Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        const std::string_view reason = TerminalUnavailableReason();
        throw reason.empty() ? NoTerminalError() : NoTerminalError(std::string(reason));
    }
    if (!terminal->SupportsVt())
    {
        throw Error("this terminal has no escape sequences, so a list cannot be drawn on it");
    }
    return *terminal;
}

bool IsPlain(const KeyEvent& key, Key which) noexcept
{
    return key.key == which && key.modifiers == Modifier::None;
}

bool IsPlainChar(const KeyEvent& key, char32_t c) noexcept
{
    return key.key == Key::Char && key.modifiers == Modifier::None && key.codepoint == c;
}

} // namespace

struct ListView::Impl
{
    explicit Impl(Console& owner)
        : console(owner), terminal(TerminalFor(owner)), color(owner.TerminalColor()),
          marker(owner.Unicode() ? "\xE2\x9D\xAF " : "> "), pause(owner), renderer(terminal, color)
    {
    }

    Console& console;
    Terminal& terminal;
    ColorDepth color;
    std::string marker; // U+276F and a space: two cells, as is "> "
    detail::StatusPause pause;
    detail::Renderer renderer;
    std::optional<RawMode> raw;
    TerminalSize size{};
    std::vector<ListLine> header;
    std::vector<ListLine> rows;
    std::vector<ListLine> footer;
    std::size_t selected = 0;
    std::size_t top = 0;
    bool shown = false;

    void Show()
    {
        if (shown)
        {
            return;
        }
        raw.emplace(terminal, RawKind::Editor);
        size = terminal.Size();
        renderer.Begin(size, {}, true);
        shown = true;
    }

    void Hide() noexcept
    {
        if (!shown)
        {
            return;
        }
        shown = false;
        try
        {
            renderer.Erase();
        }
        catch (...)
        {
        }
        raw.reset();
    }

    bool Selectable(std::size_t row) const noexcept
    {
        return row < rows.size() && rows[row].selectable;
    }

    void SelectNear(std::size_t row) noexcept
    {
        if (rows.empty())
        {
            selected = 0;
            return;
        }
        row = std::min(row, rows.size() - 1);
        for (std::size_t i = row; i < rows.size(); ++i)
        {
            if (rows[i].selectable)
            {
                selected = i;
                return;
            }
        }
        for (std::size_t i = row + 1; i-- > 0;)
        {
            if (rows[i].selectable)
            {
                selected = i;
                return;
            }
        }
        selected = row;
    }

    // One step up or down among the rows that can be selected, wrapping around.
    void Step(bool down) noexcept
    {
        if (rows.empty())
        {
            return;
        }
        std::size_t row = selected;
        for (std::size_t tries = 0; tries < rows.size(); ++tries)
        {
            row = down ? (row + 1) % rows.size() : (row + rows.size() - 1) % rows.size();
            if (rows[row].selectable)
            {
                selected = row;
                return;
            }
        }
    }

    // Screen rows a line takes, with `lead` cells before each of its lines.
    std::size_t Height(const ListLine& line, std::size_t lead) const
    {
        const std::size_t columns = std::max<std::size_t>(size.columns, 1);
        std::size_t height = 0;
        std::size_t width = lead;
        const auto endLine = [&] {
            height += std::max<std::size_t>(1, (width + columns - 1) / columns);
            width = lead;
        };
        for (const ListSpan& span : line.spans)
        {
            std::string_view text = span.text;
            for (std::size_t newline; (newline = text.find('\n')) != std::string_view::npos;)
            {
                width += DisplayWidth(text.substr(0, newline));
                endLine();
                text.remove_prefix(newline + 1);
            }
            width += DisplayWidth(text);
        }
        endLine();
        return height;
    }

    void Add(detail::FrameLayout& layout, const ListLine& line, std::string_view lead, bool highlight) const
    {
        const std::string indent(lead.empty() ? 0 : DisplayWidth(lead), ' ');
        if (!lead.empty())
        {
            layout.AddText(lead, highlight ? styles::Selected : Style(), detail::FrameLayout::kUntracked);
        }
        for (const ListSpan& span : line.spans)
        {
            const bool value = span.style.IsPlain() || span.style == styles::Link || span.style == styles::Sensitive;
            const Style style = highlight && value ? styles::Selected : span.style;
            std::string_view text = span.text;
            for (;;)
            {
                const std::size_t newline = text.find('\n');
                layout.AddText(text.substr(0, newline), style, detail::FrameLayout::kUntracked);
                if (newline == std::string_view::npos)
                {
                    break;
                }
                layout.LineBreak();
                layout.AddText(indent, {}, detail::FrameLayout::kUntracked);
                text.remove_prefix(newline + 1);
            }
        }
    }

    void Draw()
    {
        // Rows in view: the header and the footer always fit, and the rows get what is left of the window.
        const std::size_t lead = DisplayWidth(marker);
        std::size_t room = size.rows > 1 ? static_cast<std::size_t>(size.rows) - 1 : 1;
        for (const ListLine& line : header)
        {
            room -= std::min(room, Height(line, 0));
        }
        for (const ListLine& line : footer)
        {
            room -= std::min(room, Height(line, 0));
        }
        room = std::max<std::size_t>(room, 1);
        if (selected < top)
        {
            top = selected;
        }
        const auto heights = [&](std::size_t from, std::size_t to) {
            std::size_t total = 0;
            for (std::size_t i = from; i <= to && i < rows.size(); ++i)
            {
                total += Height(rows[i], lead);
            }
            return total;
        };
        while (top < selected && heights(top, selected) > room)
        {
            ++top;
        }
        // Fill the window downwards, then upwards if the list ends first.
        std::size_t end = top;
        std::size_t used = 0;
        while (end < rows.size() && (end == top || used + Height(rows[end], lead) <= room))
        {
            used += Height(rows[end], lead);
            ++end;
        }
        while (top > 0 && used + Height(rows[top - 1], lead) <= room)
        {
            --top;
            used += Height(rows[top], lead);
        }

        detail::FrameLayout layout(size.columns, color);
        bool first = true;
        const auto next = [&] {
            if (!first)
            {
                layout.LineBreak();
            }
            first = false;
        };
        for (const ListLine& line : header)
        {
            next();
            Add(layout, line, {}, false);
        }
        const std::string blank(lead, ' ');
        for (std::size_t i = top; i < end; ++i)
        {
            next();
            if (i == selected)
            {
                layout.MarkCursor();
            }
            Add(layout, rows[i], i == selected ? std::string_view(marker) : std::string_view(blank), i == selected);
        }
        for (const ListLine& line : footer)
        {
            next();
            Add(layout, line, {}, false);
        }
        renderer.Draw(layout.Finish(), size, false);
    }
};

ListView::ListView(Console& console) : _impl(std::make_unique<Impl>(console))
{
}

ListView::~ListView()
{
    _impl->Hide();
}

void ListView::SetHeader(std::vector<ListLine> lines)
{
    _impl->header = std::move(lines);
}

void ListView::SetRows(std::vector<ListLine> rows)
{
    _impl->rows = std::move(rows);
    _impl->SelectNear(_impl->selected);
    _impl->top = std::min(_impl->top, _impl->selected);
}

void ListView::SetFooter(std::vector<ListLine> lines)
{
    _impl->footer = std::move(lines);
}

std::size_t ListView::Selected() const noexcept
{
    return _impl->selected;
}

void ListView::Select(std::size_t row) noexcept
{
    _impl->SelectNear(row);
}

std::optional<KeyEvent> ListView::NextKey(std::optional<std::chrono::milliseconds> timeout)
{
    Impl& view = *_impl;
    view.Show();
    view.Draw();
    for (;;)
    {
        std::optional<KeyEvent> key = view.terminal.ReadKey(timeout);
        if (!key)
        {
            if (timeout)
            {
                return std::nullopt;
            }
            continue;
        }
        const std::size_t page = std::max<std::size_t>(1, view.size.rows > 2 ? view.size.rows / 2 : 1);
        if (key->key == Key::Resize)
        {
            view.size = view.terminal.Size();
            view.renderer.Resized(view.size);
        }
        else if (key->key == Key::Resume)
        {
            view.size = view.terminal.Size();
            view.renderer.Begin(view.size, {}, true);
        }
        else if (IsPlain(*key, Key::Up) || key->IsCtrl('p') || IsPlainChar(*key, 'k'))
        {
            view.Step(false);
        }
        else if (IsPlain(*key, Key::Down) || key->IsCtrl('n') || IsPlainChar(*key, 'j'))
        {
            view.Step(true);
        }
        else if (IsPlain(*key, Key::Home))
        {
            view.SelectNear(0);
        }
        else if (IsPlain(*key, Key::End))
        {
            view.SelectNear(view.rows.empty() ? 0 : view.rows.size() - 1);
        }
        else if (IsPlain(*key, Key::PageUp))
        {
            view.SelectNear(view.selected > page ? view.selected - page : 0);
        }
        else if (IsPlain(*key, Key::PageDown))
        {
            view.SelectNear(std::min(view.selected + page, view.rows.empty() ? 0 : view.rows.size() - 1));
        }
        else
        {
            return key;
        }
        view.Draw();
    }
}

void ListView::Suspend()
{
    _impl->Hide();
}

void ListView::Close(std::string_view summary)
{
    Impl& view = *_impl;
    const bool wasShown = view.shown;
    view.Hide();
    if (summary.empty())
    {
        return;
    }
    if (wasShown)
    {
        // Where the view was: a frame of its own, left on the screen.
        detail::FrameLayout layout(view.size.columns, view.color);
        layout.AddRaw(summary);
        view.renderer.Draw(layout.Finish(), view.size);
        view.renderer.Finish();
        return;
    }
    view.terminal.Write(std::string(summary) + "\r\n");
}

} // namespace pash::console
