#include "Commands.h"
#include "Repo.h"

#include <pash/console/Style.h>
#include <pash/console/Table.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace pash::plugins::git
{

namespace
{

std::string TwoDigits(unsigned value)
{
    return (value < 10 ? "0" : "") + std::to_string(value);
}

/// "2026-11-26 14:02" in UTC, as `profile info` shows times; the text as it is if it is not a number.
std::string FormatTime(std::string_view seconds)
{
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(seconds.data(), seconds.data() + seconds.size(), value);
    if (error != std::errc() || end != seconds.data() + seconds.size())
    {
        return std::string(seconds);
    }
    using namespace std::chrono;
    const sys_seconds time{ std::chrono::seconds(value) };
    const sys_days day = floor<days>(time);
    const year_month_day date(day);
    const hh_mm_ss<minutes> clock(floor<minutes>(time - day));
    return std::to_string(static_cast<int>(date.year())) + "-" + TwoDigits(static_cast<unsigned>(date.month())) + "-" +
           TwoDigits(static_cast<unsigned>(date.day())) + " " +
           TwoDigits(static_cast<unsigned>(clock.hours().count())) + ":" +
           TwoDigits(static_cast<unsigned>(clock.minutes().count()));
}

} // namespace

sdk::ExitCode Log(sdk::Context& ctx, const sdk::Arguments& args)
{
    Repo repo(ctx);
    repo.Require();
    if (!repo.HasCommits())
    {
        return sdk::ExitCode::Ok;
    }
    // Commits end in NUL (-z), fields in US: no subject can break the table. Times are the committer's: when the
    // change came to this history.
    const std::string text =
        repo.Git().Run({ .args = { "log", "--no-show-signature", "-z", "-n", std::to_string(args.Integer("count")),
                                   "--format=%h%x1f%ct%x1f%s" },
                         .readOnly = true });

    console::Table table;
    for (std::size_t at = 0; at < text.size();)
    {
        const std::size_t end = std::min(text.find('\0', at), text.size());
        const std::string_view commit = std::string_view(text).substr(at, end - at);
        at = end + 1;
        const std::size_t first = commit.find('\x1f');
        const std::size_t second = commit.find('\x1f', first == std::string_view::npos ? first : first + 1);
        if (second == std::string_view::npos)
        {
            continue;
        }
        table.AddRow({ console::Cell(std::string(commit.substr(0, first)), console::styles::Muted),
                       FormatTime(commit.substr(first + 1, second - first - 1)),
                       std::string(commit.substr(second + 1)) });
    }
    table.Print(ctx.GetConsole().Out());
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
