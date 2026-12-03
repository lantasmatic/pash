#include "builtins/Banner.h"

#include <pash/console/Text.h>
#include <pash/sdk/Version.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace pash::shell::builtins::banner
{

namespace
{

using console::ColorDepth;
using console::TerminalSize;

/// The logo of PassBashPro, made with https://textkool.com/en/ascii-art-generator.
// clang-format off: the rows are art
constexpr std::array<std::string_view, 21> kFullLogo = {
    R"art(          _____                    _____                    _____                    _____)art",
    R"art(         /\    \                  /\    \                  /\    \                  /\    \)art",
    R"art(        /::\    \                /::\    \                /::\    \                /::\____\)art",
    R"art(       /::::\    \              /::::\    \              /::::\    \              /:::/    /)art",
    R"art(      /::::::\    \            /::::::\    \            /::::::\    \            /:::/    /)art",
    R"art(     /:::/\:::\    \          /:::/\:::\    \          /:::/\:::\    \          /:::/    /)art",
    R"art(    /:::/__\:::\    \        /:::/__\:::\    \        /:::/__\:::\    \        /:::/____/)art",
    R"art(   /::::\   \:::\    \      /::::\   \:::\    \       \:::\   \:::\    \      /::::\    \)art",
    R"art(  /::::::\   \:::\    \    /::::::\   \:::\    \    ___\:::\   \:::\    \    /::::::\    \   _____)art",
    R"art( /:::/\:::\   \:::\    \  /:::/\:::\   \:::\    \  /\   \:::\   \:::\    \  /:::/\:::\    \ /\    \)art",
    R"art(/:::/  \:::\   \:::\____\/:::/  \:::\   \:::\____\/::\   \:::\   \:::\____\/:::/  \:::\    /::\____\)art",
    R"art(\::/    \:::\  /:::/    /\::/    \:::\  /:::/    /\:::\   \:::\   \::/    /\::/    \:::\  /:::/    /)art",
    R"art( \/____/ \:::\/:::/    /  \/____/ \:::\/:::/    /  \:::\   \:::\   \/____/  \/____/ \:::\/:::/    /)art",
    R"art(          \::::::/    /            \::::::/    /    \:::\   \:::\    \               \::::::/    /)art",
    R"art(           \::::/    /              \::::/    /      \:::\   \:::\____\               \::::/    /)art",
    R"art(            \::/    /               /:::/    /        \:::\  /:::/    /               /:::/    /)art",
    R"art(             \/____/               /:::/    /          \:::\/:::/    /               /:::/    /)art",
    R"art(                                  /:::/    /            \::::::/    /               /:::/    /)art",
    R"art(                                 /:::/    /              \::::/    /               /:::/    /)art",
    R"art(                                 \::/    /                \::/    /                \::/    /)art",
    R"art(                                  \/____/                  \/____/                  \/____/)art",
};
// clang-format on

/// "PASH" in figlet's standard font, for small windows.
// clang-format off: the rows are art
constexpr std::array<std::string_view, 5> kCompactLogo = {
    R"art( ____   _    ____  _   _)art",
    R"art(|  _ \ / \  / ___|| | | |)art",
    R"art(| |_) / _ \ \___ \| |_| |)art",
    R"art(|  __/ ___ \ ___) |  _  |)art",
    R"art(|_| /_/   \_\____/|_| |_|)art",
};
// clang-format on

/// As PassBashPro said it.
constexpr std::string_view kThanks = "Thanks for your using";

constexpr std::string_view kHint = "Press any key to return.";

constexpr int kPreambleMargin = 1; ///< Columns left of the start-up banner.
constexpr int kPreambleGap = 4;    ///< Columns between its logo and its info.

constexpr int kHues = 72;           ///< Steps round the rainbow.
constexpr int kFramesPerTurn = 100; ///< Frames for the colors to go once round.

/**
 * @brief How a line is colored.
 */
enum class Ink : std::uint8_t
{
    Rainbow, ///< Every character in the gradient.
    Shaded,  ///< The fill (':') in the gradient, the outline in a darker shade of it.
    Muted,   ///< Dim, and still.
};

struct Line
{
    std::string text;
    Ink ink = Ink::Rainbow;
    bool logo = false; ///< A row of the logo: centered with the other rows, so that they keep their places.
};

struct Block
{
    std::vector<Line> lines;
    int width = 0;     ///< The widest line.
    int logoWidth = 0; ///< The widest row of the logo.

    int Height() const noexcept
    {
        return static_cast<int>(lines.size());
    }
};

int Width(std::string_view text) noexcept
{
    return static_cast<int>(text.size());
}

/**
 * @brief "Thanks for your using" as "T H A N K S  F O R  Y O U R  U S I N G": the letters one space apart, the words
 * two. A word in parentheses, such as "(C)", stays as it is.
 */
std::string Spaced(std::string_view text)
{
    std::string spaced;
    std::size_t start = 0;
    while (start < text.size())
    {
        std::size_t end = text.find(' ', start);
        if (end == std::string_view::npos)
        {
            end = text.size();
        }
        const std::string_view word = text.substr(start, end - start);
        if (!word.empty())
        {
            if (!spaced.empty())
            {
                spaced += "  ";
            }
            if (word.front() == '(')
            {
                spaced += word;
            }
            else
            {
                for (std::size_t i = 0; i < word.size(); ++i)
                {
                    if (i > 0)
                    {
                        spaced += ' ';
                    }
                    spaced += static_cast<char>(std::toupper(static_cast<unsigned char>(word[i])));
                }
            }
        }
        start = end + 1;
    }
    return spaced;
}

template <std::size_t N>
void AddLogo(std::vector<Line>& lines, const std::array<std::string_view, N>& logo, Ink ink)
{
    for (const std::string_view row : logo)
    {
        lines.push_back({ std::string(row), ink, true });
    }
}

Block Make(std::vector<Line> lines)
{
    Block block;
    for (const Line& line : lines)
    {
        block.width = std::max(block.width, Width(line.text));
        if (line.logo)
        {
            block.logoWidth = std::max(block.logoWidth, Width(line.text));
        }
    }
    block.lines = std::move(lines);
    return block;
}

const Block& FullBlock()
{
    static const Block block = [] {
        std::vector<Line> lines;
        lines.push_back({ Spaced(PASH_COPYRIGHT) });
        lines.push_back({});
        AddLogo(lines, kFullLogo, Ink::Shaded);
        lines.push_back({});
        lines.push_back({ Spaced(kThanks) });
        lines.push_back({});
        lines.push_back({ "pash " PASH_VERSION, Ink::Muted });
        return Make(std::move(lines));
    }();
    return block;
}

const Block& CompactBlock()
{
    static const Block block = [] {
        const TerminalSize full = FullSize();
        std::vector<Line> lines;
        lines.push_back({ PASH_COPYRIGHT });
        lines.push_back({});
        AddLogo(lines, kCompactLogo, Ink::Rainbow);
        lines.push_back({});
        lines.push_back({ std::string(kThanks) });
        lines.push_back({});
        lines.push_back({ "pash " PASH_VERSION, Ink::Muted });
        lines.push_back({});
        lines.push_back({ "Enlarge the window to at least " + std::to_string(full.columns) + "x" +
                              std::to_string(full.rows) + " for the full logo.",
                          Ink::Muted });
        return Make(std::move(lines));
    }();
    return block;
}

const Block& BlockFor(TerminalSize size)
{
    return Choose(size) == Variant::Full ? FullBlock() : CompactBlock();
}

/**
 * @brief The rainbow at a step, in full or, for an outline, darker.
 */
console::Style RainbowStyle(int hue, bool dark)
{
    constexpr double saturation = 0.85;
    const double value = dark ? 0.55 : 1.0;
    const double h = 6.0 * hue / kHues;
    const double f = h - std::floor(h);
    const double p = value * (1 - saturation);
    const double q = value * (1 - saturation * f);
    const double t = value * (1 - saturation * (1 - f));
    double red = value;
    double green = t;
    double blue = p;
    switch (static_cast<int>(h) % 6)
    {
    case 0:
        break;
    case 1:
        red = q;
        green = value;
        break;
    case 2:
        red = p;
        green = value;
        blue = t;
        break;
    case 3:
        red = p;
        green = q;
        blue = value;
        break;
    case 4:
        red = t;
        green = p;
        blue = value;
        break;
    default:
        green = p;
        blue = q;
        break;
    }
    const auto byte = [](double c) { return static_cast<std::uint8_t>(std::lround(c * 255)); };
    return console::Style().Fg(console::Color::Rgb(byte(red), byte(green), byte(blue)));
}

/**
 * @brief The step of the rainbow at a place of the block in a frame: a diagonal band, moving right and down.
 */
int HueAt(int x, int y, const Block& block, std::size_t frame)
{
    const double place = static_cast<double>(x) / block.width + static_cast<double>(y) / (3.0 * block.Height());
    const double turn = static_cast<double>(frame % kFramesPerTurn) / kFramesPerTurn;
    double position = place - turn;
    position -= std::floor(position);
    return std::min(kHues - 1, static_cast<int>(position * kHues));
}

/**
 * @brief The SGR of each step of the rainbow, made once a frame.
 */
class Palette
{
public:
    explicit Palette(ColorDepth depth) : _depth(depth)
    {
    }

    const std::string& Sgr(int hue, bool dark)
    {
        std::optional<std::string>& sgr = _sgrs[static_cast<std::size_t>((dark ? kHues : 0) + hue)];
        if (!sgr)
        {
            sgr = console::Sgr(RainbowStyle(hue, dark), _depth);
        }
        return *sgr;
    }

private:
    ColorDepth _depth;
    std::array<std::optional<std::string>, 2 * kHues> _sgrs;
};

/**
 * @brief Where a line starts: centered on its own, or, for a row of the logo, with the logo.
 */
int LeftOf(const Line& line, const Block& block, int columns)
{
    return (columns - (line.logo ? block.logoWidth : Width(line.text))) / 2;
}

/**
 * @brief Append characters [first, end) of a line in the rainbow.
 * @param x The column of the line's first character in the block, for the gradient.
 * @param y The line's place in the block.
 */
void AppendRainbow(std::string& bytes, const Line& line, int first, int end, int x, const Block& block, int y,
                   std::size_t frame, Palette& palette)
{
    // One SGR for each run of a color; spaces show none, so they do not end a run.
    const std::string* current = nullptr;
    for (int i = first; i < end; ++i)
    {
        const char c = line.text[static_cast<std::size_t>(i)];
        if (c != ' ')
        {
            const bool dark = line.ink == Ink::Shaded && c != ':';
            const std::string& sgr = palette.Sgr(HueAt(x + i, y, block, frame), dark);
            if (&sgr != current)
            {
                bytes += sgr;
                current = &sgr;
            }
        }
        bytes += c;
    }
    if (current)
    {
        bytes += console::kSgrReset;
    }
}

/**
 * @brief Draw what fits of a line, starting at a column that may be off the screen.
 * @param y The line's place in the block, for the gradient.
 */
void DrawLine(std::string& bytes, const Line& line, int row, int left, int columns, const Block& block, int y,
              std::size_t frame, ColorDepth depth, Palette& palette)
{
    const int first = std::max(0, -left);
    const int end = std::min(Width(line.text), columns - left);
    if (first >= end)
    {
        return;
    }
    bytes += "\x1b[" + std::to_string(row + 1) + ";" + std::to_string(left + first + 1) + "H";

    const std::string_view text =
        std::string_view(line.text).substr(static_cast<std::size_t>(first), static_cast<std::size_t>(end - first));
    if (line.ink == Ink::Muted || depth == ColorDepth::None)
    {
        bytes += console::Paint(text, line.ink == Ink::Muted ? console::styles::Muted : console::Style(), depth);
        return;
    }

    const int blockLeft = (columns - block.width) / 2;
    AppendRainbow(bytes, line, first, end, left - blockLeft, block, y, frame, palette);
}

} // namespace

TerminalSize FullSize()
{
    const Block& block = FullBlock();
    // A blank row and the hint below the block.
    return { static_cast<std::uint16_t>(block.width), static_cast<std::uint16_t>(block.Height() + 2) };
}

Variant Choose(TerminalSize size)
{
    const TerminalSize full = FullSize();
    return size.columns >= full.columns && size.rows >= full.rows ? Variant::Full : Variant::Compact;
}

std::string Frame(TerminalSize size, std::size_t frame, ColorDepth depth, bool full)
{
    const Block& block = BlockFor(size);
    const int columns = size.columns;
    const int rows = size.rows;
    const int top = (rows - block.Height()) / 2;
    Palette palette(depth);

    std::string bytes = "\x1b[?2026h";
    if (full)
    {
        bytes += "\x1b[H\x1b[2J";
    }
    for (int y = 0; y < block.Height(); ++y)
    {
        const Line& line = block.lines[static_cast<std::size_t>(y)];
        const int row = top + y;
        if (line.text.empty() || row < 0 || row >= rows)
        {
            continue;
        }
        // After the first frame only the colors change.
        if (!full && (line.ink == Ink::Muted || depth == ColorDepth::None))
        {
            continue;
        }
        DrawLine(bytes, line, row, LeftOf(line, block, columns), columns, block, y, frame, depth, palette);
    }
    if (full && rows >= block.Height() + 2)
    {
        const Line hint{ std::string(kHint), Ink::Muted };
        DrawLine(bytes, hint, rows - 1, LeftOf(hint, block, columns), columns, block, 0, frame, depth, palette);
    }
    bytes += "\x1b[?2026l";
    return bytes;
}

std::string PlainText(TerminalSize size)
{
    const Block& block = BlockFor(size);
    const int columns = size.columns;
    std::string text;
    for (const Line& line : block.lines)
    {
        const int left = LeftOf(line, block, columns);
        const int first = std::max(0, -left);
        const int end = std::min(Width(line.text), columns - left);
        if (first < end)
        {
            text.append(static_cast<std::size_t>(std::max(0, left)), ' ');
            text.append(line.text, static_cast<std::size_t>(first), static_cast<std::size_t>(end - first));
        }
        text += "\r\n";
    }
    return text;
}

namespace
{

/**
 * @brief A line of the start-up banner's info: its bytes, colors included, and its width on the screen.
 */
struct InfoLine
{
    std::string bytes;
    int width = 0;

    void Add(std::string_view text, const console::Style& style, ColorDepth depth)
    {
        bytes += console::Paint(text, style, depth);
        width += static_cast<int>(console::DisplayWidth(text));
    }
};

std::vector<InfoLine> PreambleInfoLines(const PreambleInfo& info, ColorDepth depth)
{
    std::vector<InfoLine> lines(4);
    lines[0].Add("pash " PASH_VERSION, console::styles::Strong, depth);
    lines[1].Add(PASH_COPYRIGHT, console::styles::Muted, depth);

    lines[2].Add("home     ", console::styles::Muted, depth);
    lines[2].Add(console::EscapeControls(info.home), console::Style(), depth);
    if (!info.homeSource.empty())
    {
        lines[2].Add(" (" + info.homeSource + ")", console::styles::Muted, depth);
    }

    lines[3].Add("plugins  ", console::styles::Muted, depth);
    lines[3].Add(std::to_string(info.plugins) + " loaded", console::Style(), depth);
    if (info.pluginProblems > 0)
    {
        lines[3].Add(", " + std::to_string(info.pluginProblems) + " not: see 'plugins'", console::styles::Warning,
                     depth);
    }
    return lines;
}

const Block& PreambleLogo()
{
    static const Block block = [] {
        std::vector<Line> lines;
        AddLogo(lines, kCompactLogo, Ink::Rainbow);
        return Make(std::move(lines));
    }();
    return block;
}

void AppendLogoRow(std::string& bytes, const Block& logo, int y, ColorDepth depth, Palette& palette)
{
    const Line& line = logo.lines[static_cast<std::size_t>(y)];
    if (depth == ColorDepth::None)
    {
        bytes += line.text;
    }
    else
    {
        AppendRainbow(bytes, line, 0, Width(line.text), 0, logo, y, 0, palette);
    }
}

} // namespace

std::string Preamble(const PreambleInfo& info, TerminalSize size, ColorDepth depth)
{
    const Block& logo = PreambleLogo();
    const std::vector<InfoLine> infoLines = PreambleInfoLines(info, depth);
    int infoWidth = 0;
    for (const InfoLine& line : infoLines)
    {
        infoWidth = std::max(infoWidth, line.width);
    }
    const bool beside = size.columns >= kPreambleMargin + logo.logoWidth + kPreambleGap + infoWidth;

    const std::string margin(kPreambleMargin, ' ');
    Palette palette(depth);
    std::string bytes;
    if (beside)
    {
        const int rows = std::max(logo.Height(), static_cast<int>(infoLines.size()));
        for (int y = 0; y < rows; ++y)
        {
            bytes += margin;
            int width = 0;
            if (y < logo.Height())
            {
                AppendLogoRow(bytes, logo, y, depth, palette);
                width = Width(logo.lines[static_cast<std::size_t>(y)].text);
            }
            if (y < static_cast<int>(infoLines.size()))
            {
                bytes.append(static_cast<std::size_t>(logo.logoWidth - width + kPreambleGap), ' ');
                bytes += infoLines[static_cast<std::size_t>(y)].bytes;
            }
            bytes += "\r\n";
        }
    }
    else
    {
        for (int y = 0; y < logo.Height(); ++y)
        {
            bytes += margin;
            AppendLogoRow(bytes, logo, y, depth, palette);
            bytes += "\r\n";
        }
        bytes += "\r\n";
        for (const InfoLine& line : infoLines)
        {
            bytes += margin + line.bytes + "\r\n";
        }
    }

    bytes += "\r\n" + margin + "Type '";
    bytes += console::Paint("help", console::styles::Hint, depth);
    bytes += "' for commands, ";
    bytes += console::Paint("Tab", console::styles::Hint, depth);
    bytes += " to complete, ";
    bytes += console::Paint("Ctrl-D", console::styles::Hint, depth);
    bytes += " to exit.\r\n\r\n";
    return bytes;
}

} // namespace pash::shell::builtins::banner
