#include "ShellTest.h"

#include "Clipboard.h"
#include "platform/Clipboard.h"

#include "console/FakeTerminal.h"
#include "core/TempDir.h"

#include <pash/algo/Hash.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

namespace
{

std::span<const std::byte> Bytes(std::string_view text)
{
    return std::as_bytes(std::span<const char>(text.data(), text.size()));
}

ClearRequest Request(std::string_view text, std::string backend = "xclip", int delay = 30)
{
    ClearRequest request;
    request.backend = std::move(backend);
    request.delay = std::chrono::seconds(delay);
    request.key = algo::Key::Random();
    request.digest = algo::KeyedHash(request.key, Bytes(text));
    return request;
}

/**
 * @brief An environment and a PATH made of maps.
 */
struct System
{
    std::map<std::string, std::string> env;
    std::set<std::string> programs;

    platform::EnvironmentLookup Env() const
    {
        return [this](const char* name) -> std::optional<std::string> {
            const auto it = env.find(name);
            return it == env.end() ? std::nullopt : std::optional(it->second);
        };
    }

    platform::ProgramFinder Find() const
    {
        return [this](std::string_view name) -> std::optional<std::filesystem::path> {
            if (programs.contains(std::string(name)))
            {
                return std::filesystem::path("/usr/bin") / name;
            }
            return std::nullopt;
        };
    }

    std::string Detect(console::Terminal* terminal = nullptr) const
    {
        const platform::DetectedClipboard detected = platform::DetectClipboard(Env(), Find(), terminal);
        return detected.backend ? std::string(detected.backend->Name()) : "none: " + detected.problem;
    }
};

} // namespace

TEST_CASE("a clear request survives the trip to the helper")
{
    const ClearRequest request = Request("hunter2", "wl-copy", 45);
    const algo::SecureString encoded = EncodeClearRequest(request);
    CHECK(encoded.View().starts_with("pash-clear-clipboard 1\nwl-copy\n45\n"));
    CHECK(encoded.View().find("hunter2") == std::string_view::npos);

    const std::optional<ClearRequest> decoded = DecodeClearRequest(encoded.View());
    REQUIRE(decoded);
    CHECK(decoded->backend == "wl-copy");
    CHECK(decoded->delay == std::chrono::seconds(45));
    CHECK(decoded->digest == request.digest);
    CHECK(algo::KeyedHash(decoded->key, Bytes("hunter2")) == request.digest);
}

TEST_CASE("a malformed clear request is refused")
{
    const std::string good(EncodeClearRequest(Request("x")).View());
    const auto replaceLine = [&](int index, std::string_view line) {
        std::string text;
        std::size_t start = 0;
        for (int i = 0; i < 5; ++i)
        {
            const std::size_t end = good.find('\n', start);
            text += i == index ? std::string(line) : good.substr(start, end - start);
            text += '\n';
            start = end + 1;
        }
        return text;
    };

    CHECK(DecodeClearRequest(good));
    CHECK_FALSE(DecodeClearRequest(""));
    CHECK_FALSE(DecodeClearRequest(good.substr(0, good.size() - 1))); // no final line feed
    CHECK_FALSE(DecodeClearRequest(good + "extra\n"));
    CHECK_FALSE(DecodeClearRequest(replaceLine(0, "pash-clear-clipboard 2")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(1, "")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(1, "../../bin/sh")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(2, "0")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(2, "-5")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(2, "86401")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(2, "30s")));
    CHECK_FALSE(DecodeClearRequest(replaceLine(3, std::string(64, 'g'))));
    CHECK_FALSE(DecodeClearRequest(replaceLine(3, std::string(62, 'a'))));
    CHECK_FALSE(DecodeClearRequest(replaceLine(4, std::string(64, 'A')))); // lower case only
}

TEST_CASE("the helper clears the clipboard only if it still holds what pash copied")
{
    const auto state = std::make_shared<ClipboardState>();
    FakeClipboard clipboard(state);
    const ClearRequest request = Request("hunter2");

    state->text = "hunter2";
    CHECK(ClearIfUnchanged(clipboard, request.key, request.digest) == ClearOutcome::Cleared);
    CHECK_FALSE(state->text);
    CHECK(state->clears == 1);

    state->text = "something the user copied since";
    CHECK(ClearIfUnchanged(clipboard, request.key, request.digest) == ClearOutcome::Changed);
    CHECK(state->text == "something the user copied since");

    state->text = "hunter2";
    state->readable = false;
    CHECK(ClearIfUnchanged(clipboard, request.key, request.digest) == ClearOutcome::Unreadable);
    CHECK(state->text == "hunter2");

    state->readable = true;
    state->text.reset();
    CHECK(ClearIfUnchanged(clipboard, request.key, request.digest) == ClearOutcome::Unreadable);

    FakeClipboard writeOnly(state, false);
    state->text = "hunter2";
    CHECK(ClearIfUnchanged(writeOnly, request.key, request.digest) == ClearOutcome::Unreadable);
    CHECK(state->clears == 1);
}

#ifdef PASH_PLATFORM_WINDOWS
TEST_CASE("on Windows, the native clipboard is chosen whatever the environment and the programs installed")
{
    System system;
    console::test::FakeTerminal terminal({ 80, 24 });
    CHECK(system.Detect() == "windows");
    CHECK(system.Detect(&terminal) == "windows"); // before OSC 52

    system.programs = { "wl-copy", "wl-paste", "xclip", "xsel", "pbcopy", "pbpaste" };
    system.env["DISPLAY"] = ":0";
    system.env["WAYLAND_DISPLAY"] = "wayland-0";
    CHECK(system.Detect() == "windows");

    // PASH_CLIPBOARD still chooses, or turns the clipboard off.
    system.env["PASH_CLIPBOARD"] = "none";
    CHECK(system.Detect() == "none: PASH_CLIPBOARD is 'none'");
    system.env["PASH_CLIPBOARD"] = "xsel";
    CHECK(system.Detect() == "xsel");
    system.env["PASH_CLIPBOARD"] = "windows";
    CHECK(system.Detect() == "windows");
    system.env["PASH_CLIPBOARD"] = "auto";
    CHECK(system.Detect() == "windows");
}
#else
TEST_CASE("the clipboard is chosen from the environment and the programs installed")
{
    System system;
    CHECK(system.Detect().starts_with("none: install wl-clipboard"));

    system.programs = { "wl-copy", "wl-paste", "xclip", "xsel" };
    CHECK(system.Detect().starts_with("none: ")); // no display at all

    system.env["DISPLAY"] = ":0";
    CHECK(system.Detect() == "xclip");
    system.programs.erase("xclip");
    CHECK(system.Detect() == "xsel");

    system.env["WAYLAND_DISPLAY"] = "wayland-0";
    CHECK(system.Detect() == "wl-copy");
    system.programs.erase("wl-paste"); // wl-copy alone cannot check what it copied
    CHECK(system.Detect() == "xsel");

    system.programs.insert("pbcopy");
    system.programs.insert("pbpaste");
    CHECK(system.Detect() == "pbcopy");

    // PASH_CLIPBOARD chooses, or turns the clipboard off.
    system.env["PASH_CLIPBOARD"] = "none";
    CHECK(system.Detect() == "none: PASH_CLIPBOARD is 'none'");
    system.env["PASH_CLIPBOARD"] = "xsel";
    CHECK(system.Detect() == "xsel");
    system.env["PASH_CLIPBOARD"] = "xclip";
    CHECK(system.Detect() == "none: PASH_CLIPBOARD is 'xclip', but 'xclip' is not installed");
    system.env["PASH_CLIPBOARD"] = "nope";
    CHECK(system.Detect() == "none: PASH_CLIPBOARD is 'nope', but unknown clipboard 'nope'");
    system.env["PASH_CLIPBOARD"] = "auto";
    CHECK(system.Detect() == "pbcopy");
}

TEST_CASE("OSC 52 is the last resort, and only on a terminal")
{
    System system;
    console::test::FakeTerminal terminal({ 80, 24 });
    CHECK(system.Detect(&terminal) == "osc52");
    terminal.vt = false;
    CHECK(system.Detect(&terminal).starts_with("none: "));
    CHECK(system.Detect().starts_with("none: "));
}

TEST_CASE("the Windows clipboard exists only on Windows")
{
    System system;
    system.env["PASH_CLIPBOARD"] = "windows";
    CHECK(system.Detect() == "none: PASH_CLIPBOARD is 'windows', but the Windows clipboard exists only on Windows");
}
#endif

TEST_CASE("OSC 52 can be chosen, and only with a terminal")
{
    System system;
    console::test::FakeTerminal terminal({ 80, 24 });
    terminal.vt = false;
    system.env["PASH_CLIPBOARD"] = "osc52";
    CHECK(system.Detect(&terminal) == "none: PASH_CLIPBOARD is 'osc52', but OSC 52 needs a terminal");
    terminal.vt = true;
    platform::DetectedClipboard osc = platform::DetectClipboard(system.Env(), system.Find(), &terminal);
    REQUIRE(osc.backend);
    CHECK_FALSE(osc.backend->CanRead());
    osc.backend->Write("hello");
    CHECK(terminal.TakeOutput() == "\x1b]52;c;aGVsbG8=\x07");
    osc.backend->Write("hi!?");
    CHECK(terminal.TakeOutput() == "\x1b]52;c;aGkhPw==\x07");
    osc.backend->Clear();
    CHECK(terminal.TakeOutput() == "\x1b]52;c;\x07");

    CHECK(system.Detect(nullptr) == "none: PASH_CLIPBOARD is 'osc52', but OSC 52 needs a terminal");
}

#ifdef PASH_PLATFORM_POSIX
TEST_CASE("a clipboard program gets the text on stdin and gives it back on stdout")
{
    // A stand-in for xclip that keeps the clipboard in a file.
    tests::TempDir dir;
    const std::filesystem::path script = dir / "xclip";
    const std::filesystem::path store = dir / "clipboard";
    std::ofstream(script) << "#!/bin/sh\n"
                             "case \"$3\" in\n"
                             "  -in) cat > '"
                          << store.string()
                          << "' ;;\n"
                             "  -out) [ -s '"
                          << store.string() << "' ] && cat '" << store.string()
                          << "' ;;\n"
                             "  *) exit 9 ;;\n"
                             "esac\n";
    std::filesystem::permissions(script, std::filesystem::perms::owner_all);
    const platform::ProgramFinder find = [&](std::string_view name) -> std::optional<std::filesystem::path> {
        return name == "xclip" ? std::optional(script) : std::nullopt;
    };

    platform::DetectedClipboard xclip = platform::MakeClipboard("xclip", find, nullptr);
    REQUIRE(xclip.backend);
    xclip.backend->Write("multi\nline secret");
    algo::SecureString read;
    console::SecretSinkFor sink(read);
    REQUIRE(xclip.backend->Read(sink));
    CHECK(read.View() == "multi\nline secret");

    const ClearRequest request = Request("multi\nline secret");
    CHECK(ClearIfUnchanged(*xclip.backend, request.key, request.digest) == ClearOutcome::Cleared);
    read.Clear();
    CHECK_FALSE(xclip.backend->Read(sink)); // empty now: the script fails, like xclip on an empty clipboard
}
#endif

TEST_CASE("ClipboardImpl copies, and asks for the clipboard to be cleared later")
{
    const auto state = std::make_shared<ClipboardState>();
    std::vector<ClearRequest> requests;
    std::chrono::seconds delay{ 30 };
    int detections = 0;
    ClipboardImpl clipboard(
        [&] {
            ++detections;
            return platform::DetectedClipboard{ std::make_unique<FakeClipboard>(state), {} };
        },
        [&](const ClearRequest& request) { requests.push_back(CopyOf(request)); }, [&] { return delay; });

    sdk::ClipboardResult result = clipboard.Copy("hunter2");
    CHECK(state->text == "hunter2");
    CHECK(result.autoClear);
    CHECK(result.clearAfter == std::chrono::seconds(30));
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].backend == "fake");
    CHECK(requests[0].delay == std::chrono::seconds(30));
    CHECK(algo::KeyedHash(requests[0].key, Bytes("hunter2")) == requests[0].digest);

    // A new key every time, so equal texts give unrelated digests.
    (void)clipboard.Copy("hunter2");
    REQUIRE(requests.size() == 2);
    CHECK(requests[1].digest != requests[0].digest);

    // clipboard-clear = 0 turns auto-clear off.
    delay = std::chrono::seconds(0);
    result = clipboard.Copy("plain");
    CHECK_FALSE(result.autoClear);
    CHECK(requests.size() == 2);
    CHECK(state->text == "plain");

    clipboard.Clear();
    CHECK_FALSE(state->text);
    CHECK(detections == 1); // detected once, on first use
}

TEST_CASE("ClipboardImpl without a clipboard, a write-only one, or a helper that cannot start")
{
    ClipboardImpl none([] { return platform::DetectedClipboard{ nullptr, "install xclip" }; }, {},
                       [] { return std::chrono::seconds(30); });
    try
    {
        (void)none.Copy("x");
        FAIL("expected an error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(std::string(e.what()) == "no clipboard is available");
        CHECK(e.Hint() == "install xclip");
    }
    CHECK_THROWS_AS(none.Clear(), sdk::Error);

    const auto state = std::make_shared<ClipboardState>();
    int scheduled = 0;
    ClipboardImpl writeOnly(
        [&] { return platform::DetectedClipboard{ std::make_unique<FakeClipboard>(state, false), {} }; },
        [&](const ClearRequest&) { ++scheduled; }, [] { return std::chrono::seconds(30); });
    CHECK_FALSE(writeOnly.Copy("x").autoClear);
    CHECK(scheduled == 0);

    ClipboardImpl failing([&] { return platform::DetectedClipboard{ std::make_unique<FakeClipboard>(state), {} }; },
                          [](const ClearRequest&) { throw core::IoError("cannot start"); },
                          [] { return std::chrono::seconds(30); });
    CHECK_FALSE(failing.Copy("y").autoClear);
    CHECK(state->text == "y");
}
