#include "pash/console/Prompt.h"

#include "pash/console/Text.h"

#include "Platform.h"

#include <ctime>

namespace pash::console
{

namespace
{

constexpr const char* kWeekdays[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
constexpr const char* kMonths[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

void AppendTwoDigits(std::string& out, int value)
{
    out += static_cast<char>('0' + (value / 10) % 10);
    out += static_cast<char>('0' + value % 10);
}

int TwelveHour(int hour) noexcept
{
    const int twelve = hour % 12;
    return twelve == 0 ? 12 : twelve;
}

std::string WorkingDirectory(const PromptValues& values)
{
    const std::string& cwd = values.cwd;
    if (values.home && !values.home->empty())
    {
        const std::string& home = *values.home;
        if (cwd == home)
        {
            return "~";
        }
        if (cwd.size() > home.size() && cwd.compare(0, home.size(), home) == 0 &&
            (home.back() == '/' || cwd[home.size()] == '/'))
        {
            return "~" + cwd.substr(home.back() == '/' ? home.size() - 1 : home.size());
        }
    }
    return cwd;
}

std::string Basename(std::string path)
{
    while (path.size() > 1 && path.back() == '/')
    {
        path.pop_back();
    }
    if (path == "/" || path == "~")
    {
        return path;
    }
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string StripSgr(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '\x1b')
        {
            const std::size_t length = EscapeSequenceLength(text.substr(i));
            const std::string_view sequence = text.substr(i, length);
            const bool sgr = sequence.size() >= 3 && sequence[1] == '[' && sequence.back() == 'm';
            if (!sgr)
            {
                out += sequence;
            }
            i += length;
        }
        else
        {
            out += text[i++];
        }
    }
    return out;
}

} // namespace

std::string ExpandPrompt(std::string_view ps1, const PromptValues& values, bool color)
{
    const std::tm time = detail::LocalTime(std::chrono::system_clock::to_time_t(values.now));
    std::string out;
    out.reserve(ps1.size() + values.user.size() + values.cwd.size());

    for (std::size_t i = 0; i < ps1.size(); ++i)
    {
        const char c = ps1[i];
        if (c != '\\' || i + 1 == ps1.size())
        {
            out += c;
            continue;
        }
        const char escape = ps1[++i];
        switch (escape)
        {
        case 'u':
            out += EscapeControls(values.user);
            break;
        case 'h':
            out += EscapeControls(values.host.substr(0, values.host.find('.')));
            break;
        case 'H':
            out += EscapeControls(values.host);
            break;
        case 'w':
            out += EscapeControls(WorkingDirectory(values));
            break;
        case 'W':
            out += EscapeControls(Basename(WorkingDirectory(values)));
            break;
        case 's':
            out += EscapeControls(values.shell);
            break;
        case 'd':
            out += kWeekdays[time.tm_wday % 7];
            out += ' ';
            out += kMonths[time.tm_mon % 12];
            out += ' ';
            AppendTwoDigits(out, time.tm_mday);
            break;
        case 't':
            AppendTwoDigits(out, time.tm_hour);
            out += ':';
            AppendTwoDigits(out, time.tm_min);
            out += ':';
            AppendTwoDigits(out, time.tm_sec);
            break;
        case 'T':
            AppendTwoDigits(out, TwelveHour(time.tm_hour));
            out += ':';
            AppendTwoDigits(out, time.tm_min);
            out += ':';
            AppendTwoDigits(out, time.tm_sec);
            break;
        case '@':
            AppendTwoDigits(out, TwelveHour(time.tm_hour));
            out += ':';
            AppendTwoDigits(out, time.tm_min);
            out += time.tm_hour < 12 ? " AM" : " PM";
            break;
        case 'A':
            AppendTwoDigits(out, time.tm_hour);
            out += ':';
            AppendTwoDigits(out, time.tm_min);
            break;
        case '$':
            out += '$';
            break;
        case 'n':
            out += '\n';
            break;
        case 'e':
            out += '\x1b';
            break;
        case 'a':
            out += '\a';
            break;
        case '\\':
            out += '\\';
            break;
        case '[':
            out += kZeroWidthStart;
            break;
        case ']':
            out += kZeroWidthEnd;
            break;
        default:
            if (escape >= '0' && escape <= '7')
            {
                int value = escape - '0';
                for (int digits = 1; digits < 3 && i + 1 < ps1.size() && ps1[i + 1] >= '0' && ps1[i + 1] <= '7';
                     ++digits)
                {
                    value = value * 8 + (ps1[++i] - '0');
                }
                out += static_cast<char>(value & 0xFF);
                break;
            }
            if (values.extra)
            {
                if (const auto expansion = values.extra(escape))
                {
                    out += *expansion;
                    break;
                }
            }
            out += '\\';
            out += escape;
            break;
        }
    }
    return color ? out : StripSgr(out);
}

} // namespace pash::console
