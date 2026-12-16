// Clipboard backends that run programs (pbcopy, wl-copy, xclip, xsel) or write OSC 52, and choosing one. The native
// Windows clipboard is in ClipboardWindows.cpp.

#include "platform/Clipboard.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Secret.h>
#include <pash/console/Terminal.h>
#include <pash/core/Error.h>

#include <array>
#include <utility>
#include <vector>

namespace pash::shell::platform
{

ClipboardBackend::~ClipboardBackend() = default;

namespace
{

constexpr std::size_t kMaxClipboardRead = std::size_t{ 1 } << 20;

/**
 * @brief A clipboard reached through command-line programs, with the text on their stdin or stdout.
 */
class ProgramClipboard final : public ClipboardBackend
{
public:
    struct Commands
    {
        std::vector<std::string> write;
        std::vector<std::string> read;
    };

    ProgramClipboard(std::string name, Commands commands) : _name(std::move(name)), _commands(std::move(commands))
    {
    }

    std::string_view Name() const noexcept override
    {
        return _name;
    }

    void Write(std::string_view text) override
    {
        Run(_commands.write, text);
    }

    bool CanRead() const noexcept override
    {
        return true;
    }

    bool Read(console::SecretSink& out) override
    {
        SpawnSpec spec;
        spec.argv = _commands.read;
        spec.output = &out;
        spec.stderrMode = ChildStream::Null;
        spec.maxOutput = kMaxClipboardRead;
        try
        {
            const SpawnResult result = Spawn(spec);
            return result.exitCode == 0 && !result.outputTruncated; // an empty clipboard is an error for wl-paste
        }
        catch (const core::IoError&)
        {
            return false;
        }
    }

    /**
     * @brief Copy an empty text over it.
     * @details Never `wl-copy --clear` or `xsel --clear`: they only drop this side's selection. Where the clipboard is
     * mirrored, as WSLg mirrors the Windows one, the mirror still holds the text and puts it right back.
     */
    void Clear() override
    {
        Run(_commands.write, "");
    }

private:
    /**
     * @brief Run a program and check its status.
     * @details stdout and stderr go to the null device: xclip and wl-copy leave a process behind that serves the
     * clipboard, and it would keep a pipe open, so `pash clip ... | cat` would never end.
     */
    void Run(const std::vector<std::string>& argv, std::optional<std::string_view> input) const
    {
        SpawnSpec spec;
        spec.argv = argv;
        spec.input = input;
        spec.stdoutMode = ChildStream::Null;
        spec.stderrMode = ChildStream::Null;
        const SpawnResult result = Spawn(spec);
        if (result.exitCode != 0)
        {
            throw core::IoError("'" + _name + "' failed with status " + std::to_string(result.exitCode));
        }
    }

    std::string _name;
    Commands _commands;
};

/**
 * @brief Base64 (RFC 4648, with padding) into secure memory.
 */
void AppendBase64(algo::SecureString& out, std::string_view data)
{
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::size_t i = 0;
    for (; i + 3 <= data.size(); i += 3)
    {
        const auto a = static_cast<unsigned char>(data[i]);
        const auto b = static_cast<unsigned char>(data[i + 1]);
        const auto c = static_cast<unsigned char>(data[i + 2]);
        out.Append(kDigits[a >> 2]);
        out.Append(kDigits[((a & 0x03) << 4) | (b >> 4)]);
        out.Append(kDigits[((b & 0x0f) << 2) | (c >> 6)]);
        out.Append(kDigits[c & 0x3f]);
    }
    if (const std::size_t left = data.size() - i; left > 0)
    {
        const auto a = static_cast<unsigned char>(data[i]);
        const auto b = left > 1 ? static_cast<unsigned char>(data[i + 1]) : 0;
        out.Append(kDigits[a >> 2]);
        out.Append(kDigits[((a & 0x03) << 4) | (b >> 4)]);
        out.Append(left > 1 ? kDigits[(b & 0x0f) << 2] : '=');
        out.Append('=');
    }
}

/**
 * @brief The terminal's own clipboard, through the OSC 52 escape sequence: works over SSH, but write-only.
 */
class Osc52Clipboard final : public ClipboardBackend
{
public:
    explicit Osc52Clipboard(console::Terminal& terminal) : _terminal(terminal)
    {
    }

    std::string_view Name() const noexcept override
    {
        return "osc52";
    }

    void Write(std::string_view text) override
    {
        algo::SecureString sequence("\x1b]52;c;");
        AppendBase64(sequence, text);
        sequence.Append('\x07');
        _terminal.Write(sequence.View());
    }

    bool CanRead() const noexcept override
    {
        return false;
    }

    bool Read(console::SecretSink&) override
    {
        return false;
    }

    void Clear() override
    {
        // An empty selection; terminals that implement OSC 52 take it as "clear".
        _terminal.Write("\x1b]52;c;\x07");
    }

private:
    console::Terminal& _terminal;
};

} // namespace

DetectedClipboard MakeClipboard(std::string_view name, const ProgramFinder& find, console::Terminal* terminal)
{
    DetectedClipboard result;
    // Programs are run by their full path, found once, so a later change of PATH cannot swap them.
    const auto need = [&](std::string_view program) -> std::optional<std::string> {
        if (auto path = find(program))
        {
            return path->string();
        }
        if (result.problem.empty())
        {
            result.problem = "'" + std::string(program) + "' is not installed";
        }
        return std::nullopt;
    };

    if (name == "windows")
    {
        result.backend = MakeWindowsClipboard();
        if (!result.backend)
        {
            result.problem = "the Windows clipboard exists only on Windows";
        }
    }
    else if (name == "pbcopy")
    {
        const auto copy = need("pbcopy");
        const auto paste = need("pbpaste");
        if (copy && paste)
        {
            result.backend = std::make_unique<ProgramClipboard>(
                "pbcopy", ProgramClipboard::Commands{ .write = { *copy }, .read = { *paste } });
        }
    }
    else if (name == "wl-copy")
    {
        const auto copy = need("wl-copy");
        const auto paste = need("wl-paste");
        if (copy && paste)
        {
            result.backend = std::make_unique<ProgramClipboard>(
                "wl-copy", ProgramClipboard::Commands{ .write = { *copy }, .read = { *paste, "--no-newline" } });
        }
    }
    else if (name == "xclip")
    {
        if (const auto xclip = need("xclip"))
        {
            result.backend = std::make_unique<ProgramClipboard>(
                "xclip", ProgramClipboard::Commands{ .write = { *xclip, "-selection", "clipboard", "-in" },
                                                     .read = { *xclip, "-selection", "clipboard", "-out" } });
        }
    }
    else if (name == "xsel")
    {
        if (const auto xsel = need("xsel"))
        {
            result.backend = std::make_unique<ProgramClipboard>(
                "xsel", ProgramClipboard::Commands{ .write = { *xsel, "--clipboard", "--input" },
                                                    .read = { *xsel, "--clipboard", "--output" } });
        }
    }
    else if (name == "osc52")
    {
        if (terminal && terminal->SupportsVt())
        {
            result.backend = std::make_unique<Osc52Clipboard>(*terminal);
        }
        else
        {
            result.problem = "OSC 52 needs a terminal";
        }
    }
    else
    {
        result.problem = "unknown clipboard '" + std::string(name) + "'";
    }
    return result;
}

DetectedClipboard DetectClipboard(const EnvironmentLookup& env, const ProgramFinder& find, console::Terminal* terminal)
{
    const std::string choice = env("PASH_CLIPBOARD").value_or("");
    if (choice == "none")
    {
        return { nullptr, "PASH_CLIPBOARD is 'none'" };
    }
    if (!choice.empty() && choice != "auto")
    {
        DetectedClipboard chosen = MakeClipboard(choice, find, terminal);
        if (!chosen.backend)
        {
            chosen.problem = "PASH_CLIPBOARD is '" + choice + "', but " + chosen.problem;
        }
        return chosen;
    }

    const auto set = [&](const char* variable) {
        const auto value = env(variable);
        return value && !value->empty();
    };
    std::vector<std::string_view> candidates;
#ifdef PASH_PLATFORM_WINDOWS
    candidates.push_back("windows");
#endif
    if (find("pbcopy"))
    {
        candidates.push_back("pbcopy");
    }
    if (set("WAYLAND_DISPLAY"))
    {
        candidates.push_back("wl-copy");
    }
    if (set("DISPLAY"))
    {
        candidates.push_back("xclip");
        candidates.push_back("xsel");
    }
    for (const std::string_view name : candidates)
    {
        if (DetectedClipboard found = MakeClipboard(name, find, terminal); found.backend)
        {
            return found;
        }
    }

    // We've tried everything... use osc52 as the last resort...
    if (terminal && terminal->SupportsVt())
    {
        return MakeClipboard("osc52", find, terminal);
    }
    
#ifdef PASH_PLATFORM_WINDOWS
    return { nullptr, "clipboard service not available" };
#else
    return { nullptr, "install wl-clipboard (Wayland), xclip or xsel (X11) for clipboard support" };
#endif
}

#ifndef PASH_PLATFORM_WINDOWS
std::unique_ptr<ClipboardBackend> MakeWindowsClipboard()
{
    return nullptr;
}
#endif

} // namespace pash::shell::platform
