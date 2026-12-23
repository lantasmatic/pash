#include "Clipboard.h"

#include "platform/Platform.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/console/Terminal.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace pash::shell
{

namespace
{

constexpr std::string_view kRequestVersion = "pash-clear-clipboard 1";
constexpr std::int64_t kMaxDelaySeconds = 24 * 60 * 60; // like clipboard-clear in .pash.conf

std::span<const std::byte> BytesOf(std::string_view text) noexcept
{
    return std::as_bytes(std::span<const char>(text.data(), text.size()));
}

void AppendHex(algo::SecureString& out, std::span<const std::byte> bytes)
{
    static constexpr std::string_view kDigits = "0123456789abcdef";
    for (const std::byte b : bytes)
    {
        out.Append(kDigits[static_cast<unsigned>(b) >> 4]);
        out.Append(kDigits[static_cast<unsigned>(b) & 0x0f]);
    }
}

std::optional<unsigned> HexDigit(char c) noexcept
{
    if (c >= '0' && c <= '9')
    {
        return static_cast<unsigned>(c - '0');
    }
    if (c >= 'a' && c <= 'f')
    {
        return static_cast<unsigned>(c - 'a' + 10);
    }
    return std::nullopt;
}

/**
 * @brief Exactly 32 bytes of lower-case hex.
 */
bool ParseHex(std::string_view text, std::array<std::byte, 32>& out) noexcept
{
    if (text.size() != out.size() * 2)
    {
        return false;
    }
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const auto high = HexDigit(text[2 * i]);
        const auto low = HexDigit(text[2 * i + 1]);
        if (!high || !low)
        {
            return false;
        }
        out[i] = static_cast<std::byte>((*high << 4) | *low);
    }
    return true;
}

bool IsBackendName(std::string_view name) noexcept
{
    if (name.empty() || name.size() > 32)
    {
        return false;
    }
    for (const char c : name)
    {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
        {
            return false;
        }
    }
    return true;
}

} // namespace

algo::SecureString EncodeClearRequest(const ClearRequest& request)
{
    algo::SecureString text(kRequestVersion);
    text.Append('\n');
    text.Append(request.backend);
    text.Append('\n');
    text.Append(std::to_string(request.delay.count()));
    text.Append('\n');
    AppendHex(text, request.key.Bytes());
    text.Append('\n');
    AppendHex(text, request.digest);
    text.Append('\n');
    return text;
}

std::optional<ClearRequest> DecodeClearRequest(std::string_view text)
{
    std::vector<std::string_view> lines;
    while (!text.empty())
    {
        const std::size_t end = text.find('\n');
        if (end == std::string_view::npos)
        {
            return std::nullopt; // every line ends with a line feed
        }
        lines.push_back(text.substr(0, end));
        text.remove_prefix(end + 1);
    }
    if (lines.size() != 5 || lines[0] != kRequestVersion || !IsBackendName(lines[1]))
    {
        return std::nullopt;
    }

    std::int64_t delay = 0;
    const std::string_view delayText = lines[2];
    const auto [end, error] = std::from_chars(delayText.data(), delayText.data() + delayText.size(), delay);
    if (error != std::errc() || end != delayText.data() + delayText.size() || delay < 1 || delay > kMaxDelaySeconds)
    {
        return std::nullopt;
    }

    std::array<std::byte, algo::Key::kSize> key{};
    ClearRequest request;
    const bool keyOk = ParseHex(lines[3], key);
    if (keyOk)
    {
        request.key = algo::Key::FromBytes(key);
    }
    algo::SecureWipe(key);
    if (!keyOk || !ParseHex(lines[4], request.digest))
    {
        return std::nullopt;
    }
    request.backend = std::string(lines[1]);
    request.delay = std::chrono::seconds(delay);
    return request;
}

ClearOutcome ClearIfUnchanged(platform::ClipboardBackend& backend, const algo::Key& key, const algo::Digest& digest)
{
    algo::SecureString content;
    console::SecretSinkFor sink(content);
    if (!backend.CanRead() || !backend.Read(sink))
    {
        return ClearOutcome::Unreadable;
    }
    const algo::Digest now = algo::KeyedHash(key, BytesOf(content.View()));
    const auto view = [](const algo::Digest& d) {
        return std::string_view(reinterpret_cast<const char*>(d.data()), d.size());
    };
    if (!console::SecretsEqual(view(now), view(digest)))
    {
        return ClearOutcome::Changed;
    }
    backend.Clear();
    return ClearOutcome::Cleared;
}

int RunClipboardHelper()
{
    platform::HardenProcess();
    if (console::IsTty(console::Stream::In))
    {
        std::cerr << "pash: " << kClearClipboardOption << " is for pash's own use\n";
        return 2;
    }

    // Five lines, read without buffering: nothing more is needed, and nothing is left in a stream buffer.
    algo::SecureString text;
    algo::SecureString line;
    console::SecretSinkFor sink(line); // ReadLineFromFd() starts every line afresh
    for (int i = 0; i < 5; ++i)
    {
        try
        {
            if (!platform::ReadLineFromFd(0, sink))
            {
                return 2;
            }
        }
        catch (const core::Error&)
        {
            return 2;
        }
        text.Append(line.View());
        text.Append('\n');
    }
    line.Clear();
    std::optional<ClearRequest> request = DecodeClearRequest(text.View());
    text.Clear();
    if (!request)
    {
        return 2;
    }

    // From here on pash, which started us, no longer waits.
    platform::Daemonize();
    std::this_thread::sleep_for(request->delay);

    platform::DetectedClipboard clipboard = platform::MakeClipboard(request->backend, &platform::FindProgram, nullptr);
    if (clipboard.backend)
    {
        try
        {
            (void)ClearIfUnchanged(*clipboard.backend, request->key, request->digest);
        }
        catch (const std::exception&)
        {
            // Nobody is left to tell.
        }
    }
    return 0;
}

ClipboardImpl::ClipboardImpl(Detector detect, ClearScheduler schedule, ClearDelay delay)
    : _detect(std::move(detect)), _schedule(std::move(schedule)), _delay(std::move(delay))
{
}

ClipboardImpl::~ClipboardImpl() = default;

platform::ClipboardBackend& ClipboardImpl::Backend()
{
    if (!_detected)
    {
        _clipboard = _detect ? _detect() : platform::DetectedClipboard{ nullptr, "" };
        _detected = true;
    }
    if (!_clipboard.backend)
    {
        throw sdk::Error(sdk::ExitCode::Error, "no clipboard is available", _clipboard.problem);
    }
    return *_clipboard.backend;
}

sdk::ClipboardResult ClipboardImpl::Copy(std::string_view text)
{
    platform::ClipboardBackend& backend = Backend();
    backend.Write(text);

    sdk::ClipboardResult result;
    const std::chrono::seconds delay = _delay ? _delay() : std::chrono::seconds(0);
    if (delay.count() <= 0 || !backend.CanRead() || !_schedule)
    {
        return result;
    }
    ClearRequest request;
    request.backend = std::string(backend.Name());
    request.delay = delay;
    request.key = algo::Key::Random();
    request.digest = algo::KeyedHash(request.key, BytesOf(text));
    try
    {
        _schedule(request);
        result.autoClear = true;
        result.clearAfter = delay;
    }
    catch (const core::IoError&)
    {
        // The text is copied; the caller says that it will stay.
    }
    return result;
}

void ClipboardImpl::Clear()
{
    Backend().Clear();
}

void ClipboardImpl::SpawnClearHelper(const std::filesystem::path& executable, const ClearRequest& request)
{
    const algo::SecureString encoded = EncodeClearRequest(request);
    const std::u8string program = executable.u8string();

    platform::SpawnSpec spec;
    spec.argv = { std::string(program.begin(), program.end()), std::string(kClearClipboardOption) };
    spec.input = encoded.View();
    spec.stdoutMode = platform::ChildStream::Null;
    spec.stderrMode = platform::ChildStream::Null;
    spec.detached = true;
    const platform::SpawnResult result = platform::Spawn(spec);
    if (result.exitCode != 0)
    {
        throw core::IoError("the clipboard helper failed with status " + std::to_string(result.exitCode));
    }
}

} // namespace pash::shell
