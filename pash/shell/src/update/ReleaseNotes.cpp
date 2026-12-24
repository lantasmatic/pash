#include "update/ReleaseNotes.h"

#include <pash/console/Style.h>
#include <pash/console/Text.h>

#include <ostream>
#include <sstream>
#include <string>

namespace pash::update
{

namespace
{

/// Render one inline span and return the number of bytes consumed. Unmatched markers stay literal.
std::size_t RenderSpan(std::ostream& out, std::string_view text, console::Style style, console::UrlMatch url)
{
    if (text.starts_with("**") || text.starts_with('`'))
    {
        const bool code = text.front() == '`';
        const std::string_view marker = text.substr(0, code ? 1 : 2);
        const std::size_t end = text.find(marker, marker.size());
        if (end != std::string_view::npos && end > marker.size())
        {
            const std::string_view body = text.substr(marker.size(), end - marker.size());
            out << console::Styled{ body, code ? console::styles::Hint : style.Bold() };
            return end + marker.size();
        }
    }
    else if (text.starts_with('['))
    {
        const std::size_t label = text.find_first_of("[]", 1);
        if (label != std::string_view::npos && label > 1 && text.substr(label).starts_with("]("))
        {
            const std::size_t end = text.find_first_of("() \t", label + 2);
            if (end != std::string_view::npos && end > label + 2 && text[end] == ')')
            {
                out << console::Styled{ text.substr(1, label - 1), style } << " ("
                    << console::Styled{ text.substr(label + 2, end - label - 2), console::styles::Link } << ')';
                return end + 1;
            }
        }
    }
    else if (url.position == 0)
    {
        out << console::Styled{ text.substr(0, url.length), console::styles::Link };
        return url.length;
    }

    const auto beforeUrl = text.substr(0, url.position);
    const std::string_view plain = beforeUrl.substr(0, beforeUrl.find_first_of("*`[", 1));
    out << console::Styled{ plain, style };
    return plain.size();
}

void RenderLine(std::ostream& out, std::string_view line)
{
    console::Style style;
    const std::size_t level = line.find_first_not_of('#');
    if (level >= 1 && level <= 6 && line[level] == ' ')
    {
        style = console::styles::Selected;
        line.remove_prefix(level + 1);
    }
    else if (line.starts_with("* ") || line.starts_with("- ") || line.starts_with("+ "))
    {
        out << "  • ";
        line.remove_prefix(2);
    }
    auto url = console::FindUrl(line);
    while (!line.empty())
    {
        const auto consumed = RenderSpan(out, line, style, url);
        line.remove_prefix(consumed);
        if (url.length)
        {
            if (consumed > url.position)
            {
                url = console::FindUrl(line);
            }
            else
            {
                url.position -= consumed;
            }
        }
    }
}

} // namespace

void RenderReleaseNotes(std::ostream& out, std::string_view notes)
{
    std::istringstream lines(console::EscapeControls(notes, true));
    bool first = true;
    bool blank = false;
    for (std::string line; std::getline(lines, line);)
    {
        if (line.find_first_not_of(" \t") == std::string::npos)
        {
            blank = true;
            continue;
        }
        if (!first)
        {
            out << (blank ? "\n\n" : "\n");
        }
        RenderLine(out, line);
        first = false;
        blank = false;
    }
    if (first)
    {
        out << "No release notes provided.";
    }
}

} // namespace pash::update
