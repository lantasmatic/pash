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

constexpr console::Style kLink = console::styles::Hint.Underline();

bool StartsWithUrl(std::string_view text)
{
    return text.starts_with("https://") || text.starts_with("http://");
}

/// Render one inline span and return the number of bytes consumed. Unmatched markers stay literal.
std::size_t RenderSpan(std::ostream& out, std::string_view text, console::Style style)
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
                    << console::Styled{ text.substr(label + 2, end - label - 2), kLink } << ')';
                return end + 1;
            }
        }
    }
    else if (StartsWithUrl(text))
    {
        const std::string_view url = text.substr(0, text.find_first_of(" \t"));
        out << console::Styled{ url, kLink };
        return url.size();
    }

    std::size_t end = text.find_first_of("*`[h", 1);
    while (end != std::string_view::npos && text[end] == 'h' && !StartsWithUrl(text.substr(end)))
    {
        end = text.find_first_of("*`[h", end + 1);
    }
    const std::string_view plain = text.substr(0, end);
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
    while (!line.empty())
    {
        line.remove_prefix(RenderSpan(out, line, style));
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
