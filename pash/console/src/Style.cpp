#include "pash/console/Style.h"

#include <array>
#include <cstdlib>
#include <ios>
#include <limits>
#include <ostream>

namespace pash::console
{

namespace
{

struct Rgb
{
    int red;
    int green;
    int blue;
};

// xterm's default 16-color palette, used to approximate other colors.
constexpr std::array<Rgb, 16> kBasicPalette{ {
    { 0, 0, 0 },
    { 205, 0, 0 },
    { 0, 205, 0 },
    { 205, 205, 0 },
    { 0, 0, 238 },
    { 205, 0, 205 },
    { 0, 205, 205 },
    { 229, 229, 229 },
    { 127, 127, 127 },
    { 255, 0, 0 },
    { 0, 255, 0 },
    { 255, 255, 0 },
    { 92, 92, 255 },
    { 255, 0, 255 },
    { 0, 255, 255 },
    { 255, 255, 255 },
} };

constexpr std::array<int, 6> kCubeLevels{ 0, 95, 135, 175, 215, 255 };

int Distance(const Rgb& a, const Rgb& b) noexcept
{
    const int dr = a.red - b.red;
    const int dg = a.green - b.green;
    const int db = a.blue - b.blue;
    return dr * dr + dg * dg + db * db;
}

Rgb IndexToRgb(std::uint8_t index) noexcept
{
    if (index < 16)
    {
        return kBasicPalette[index];
    }
    if (index < 232)
    {
        const int cube = index - 16;
        return { kCubeLevels[cube / 36], kCubeLevels[(cube / 6) % 6], kCubeLevels[cube % 6] };
    }
    const int gray = 8 + 10 * (index - 232);
    return { gray, gray, gray };
}

int NearestCubeLevel(int value) noexcept
{
    int best = 0;
    for (int i = 1; i < 6; ++i)
    {
        if (std::abs(kCubeLevels[i] - value) < std::abs(kCubeLevels[best] - value))
        {
            best = i;
        }
    }
    return best;
}

std::uint8_t RgbToIndex(const Rgb& color) noexcept
{
    const int r = NearestCubeLevel(color.red);
    const int g = NearestCubeLevel(color.green);
    const int b = NearestCubeLevel(color.blue);
    const auto cube = static_cast<std::uint8_t>(16 + 36 * r + 6 * g + b);

    const int average = (color.red + color.green + color.blue) / 3;
    const int step = average < 8 ? 0 : (average - 8 + 5) / 10;
    const auto gray = static_cast<std::uint8_t>(232 + (step > 23 ? 23 : step));

    return Distance(color, IndexToRgb(gray)) < Distance(color, IndexToRgb(cube)) ? gray : cube;
}

std::uint8_t NearestBasic(const Rgb& color) noexcept
{
    std::uint8_t best = 0;
    int bestDistance = std::numeric_limits<int>::max();
    for (std::uint8_t i = 0; i < kBasicPalette.size(); ++i)
    {
        const int distance = Distance(color, kBasicPalette[i]);
        if (distance < bestDistance)
        {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}

void AppendCode(std::string& codes, int code)
{
    if (!codes.empty())
    {
        codes += ';';
    }
    codes += std::to_string(code);
}

void AppendBasic(std::string& codes, std::uint8_t index, bool background)
{
    const int base = background ? 40 : 30;
    AppendCode(codes, index < 8 ? base + index : base + 60 + (index - 8));
}

void AppendColor(std::string& codes, const Color& color, ColorDepth depth, bool background)
{
    const int extended = background ? 48 : 38;
    switch (color.kind)
    {
    case Color::Kind::Default:
        return;
    case Color::Kind::Basic:
        AppendBasic(codes, color.value, background);
        return;
    case Color::Kind::Indexed:
        if (depth >= ColorDepth::Indexed)
        {
            AppendCode(codes, extended);
            AppendCode(codes, 5);
            AppendCode(codes, color.value);
        }
        else
        {
            AppendBasic(codes, color.value < 16 ? color.value : NearestBasic(IndexToRgb(color.value)), background);
        }
        return;
    case Color::Kind::Rgb: {
        const Rgb rgb{ color.red, color.green, color.blue };
        if (depth == ColorDepth::TrueColor)
        {
            AppendCode(codes, extended);
            AppendCode(codes, 2);
            AppendCode(codes, color.red);
            AppendCode(codes, color.green);
            AppendCode(codes, color.blue);
        }
        else if (depth == ColorDepth::Indexed)
        {
            AppendCode(codes, extended);
            AppendCode(codes, 5);
            AppendCode(codes, RgbToIndex(rgb));
        }
        else
        {
            AppendBasic(codes, NearestBasic(rgb), background);
        }
        return;
    }
    }
}

int ColorIndex()
{
    // One slot per process: this library is shared, so every binary sees the same index.
    static const int index = std::ios_base::xalloc();
    return index;
}

} // namespace

ColorDepth ResolveColor(ColorPolicy policy, bool isTerminal, std::string_view term, std::string_view colorTerm,
                        std::string_view noColor) noexcept
{
    if (policy == ColorPolicy::Never)
    {
        return ColorDepth::None;
    }
    if (policy == ColorPolicy::Auto && (!isTerminal || !noColor.empty() || term == "dumb"))
    {
        return ColorDepth::None;
    }
    if (colorTerm == "truecolor" || colorTerm == "24bit" || term.ends_with("-direct"))
    {
        return ColorDepth::TrueColor;
    }
    if (term.find("256color") != std::string_view::npos)
    {
        return ColorDepth::Indexed;
    }
    return ColorDepth::Basic;
}

std::string Sgr(const Style& style, ColorDepth depth)
{
    if (depth == ColorDepth::None || style.IsPlain())
    {
        return {};
    }
    std::string codes;
    if (style.bold)
    {
        AppendCode(codes, 1);
    }
    if (style.dim)
    {
        AppendCode(codes, 2);
    }
    if (style.italic)
    {
        AppendCode(codes, 3);
    }
    if (style.underline)
    {
        AppendCode(codes, 4);
    }
    if (style.reverse)
    {
        AppendCode(codes, 7);
    }
    AppendColor(codes, style.foreground, depth, false);
    AppendColor(codes, style.background, depth, true);
    return "\x1b[" + codes + "m";
}

std::string Paint(std::string_view text, const Style& style, ColorDepth depth)
{
    std::string sgr = Sgr(style, depth);
    if (sgr.empty())
    {
        return std::string(text);
    }
    sgr.append(text);
    sgr.append(kSgrReset);
    return sgr;
}

void EnableColor(std::ios_base& stream, ColorDepth depth)
{
    stream.iword(ColorIndex()) = static_cast<long>(depth);
}

ColorDepth ColorOf(std::ios_base& stream)
{
    const long value = stream.iword(ColorIndex());
    if (value <= 0 || value > static_cast<long>(ColorDepth::TrueColor))
    {
        return ColorDepth::None;
    }
    return static_cast<ColorDepth>(value);
}

std::ostream& operator<<(std::ostream& out, const Styled& styled)
{
    const std::string sgr = Sgr(styled.style, ColorOf(out));
    if (sgr.empty())
    {
        return out << styled.text;
    }
    return out << sgr << styled.text << kSgrReset;
}

std::ostream& operator<<(std::ostream& out, const LinkedText& linked)
{
    if (ColorOf(out) == ColorDepth::None)
    {
        return out << linked.text;
    }
    linked.ForEachSpan([&](Styled span) { out << span; });
    return out;
}

} // namespace pash::console
