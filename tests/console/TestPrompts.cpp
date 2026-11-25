#include "FakeTerminal.h"

#include <pash/console/Error.h>
#include <pash/console/Progress.h>
#include <pash/console/Prompts.h>

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <string>

using namespace pash::console;
using pash::console::test::FakeConsole;
using pash::console::test::StringSecret;

TEST_CASE("ReadSecret writes into the sink and shows a * for each character, never the secret")
{
    FakeConsole fake;
    fake.Fake().Type("s3cr\xC3\xA9t").Type("\r");
    StringSecret sink;
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "s3cr\xC3\xA9t");
    CHECK(fake.Fake().screen.Row(0) == "Password: ******");
    CHECK(fake.Fake().output.find("s3cr") == std::string::npos);
    REQUIRE(fake.Fake().rawKinds.size() == 1);
    CHECK(fake.Fake().rawKinds[0] == RawKind::Secret);
    CHECK(fake.Fake().rawDepth == 0);
}

TEST_CASE("In a secret, Backspace removes one whole character, Ctrl-U everything")
{
    FakeConsole fake;
    fake.Fake().Type("ab\xE4\xB8\xAD").Type("\x7f").Type("c").Type("\x08").Type("\r");
    StringSecret sink;
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "ab");

    fake.Fake().Type("wrong").Type("\x15").Type("right\r");
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "right");
}

TEST_CASE("The mask is one symbol per character, of any kind, or nothing at all")
{
    FakeConsole fake;
    fake.Fake().Type("ab\xE4\xB8\xAD\r");
    StringSecret sink;
    SecretOptions options;
    options.mask = U'\u2022';
    ReadSecret(fake.console, "Password: ", sink, options);
    CHECK(fake.Fake().screen.Row(0) == "Password: \xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");

    FakeConsole silent;
    silent.Fake().Type("abc\r");
    options.mask = 0; // as sudo does: not even the length
    ReadSecret(silent.console, "Password: ", sink, options);
    CHECK(sink.value == "abc");
    CHECK(silent.Fake().screen.Row(0) == "Password:");
}

TEST_CASE("Ctrl-C and Ctrl-D on empty input clear the sink and throw")
{
    FakeConsole fake;
    StringSecret sink;
    fake.Fake().Type("abc\x03");
    CHECK_THROWS_AS(ReadSecret(fake.console, "Password: ", sink), InterruptedError);
    CHECK(sink.value.empty());
    CHECK(fake.Fake().screen.Row(0) == "Password: ***^C");

    fake.Fake().Type("\x04");
    CHECK_THROWS_AS(ReadSecret(fake.console, "Password: ", sink), InterruptedError);

    fake.Fake().Type("a\x04").Type("b\r"); // not empty: Ctrl-D is ignored
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "ab");

    fake.Fake().Type("abc"); // and then the input ends
    CHECK_THROWS_AS(ReadSecret(fake.console, "Password: ", sink), InterruptedError);
    CHECK(sink.value.empty());
}

TEST_CASE("A pasted secret is one line")
{
    FakeConsole fake;
    StringSecret sink;
    fake.Fake().Type("\x1b[200~pa ss\n\x1b[201~").Type("\r");
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "pa ss");

    fake.Fake().Type("\x1b[200~a\nb\x1b[201~").Type("x\r");
    ReadSecret(fake.console, "Password: ", sink);
    CHECK(sink.value == "x");
}

TEST_CASE("Prompts need a terminal")
{
    FakeConsole fake({ 40, 10 }, true, false);
    StringSecret sink;
    const std::array<std::string, 2> options{ "a", "b" };
    CHECK_THROWS_AS(ReadSecret(fake.console, "Password: ", sink), NoTerminalError);
    CHECK_THROWS_AS(ReadLine(fake.console, "Name: "), NoTerminalError);
    CHECK_THROWS_AS(Confirm(fake.console, "Sure?"), NoTerminalError);
    CHECK_THROWS_AS(Choose(fake.console, "Which?", options), NoTerminalError);
    CHECK_THROWS_AS(EditText(fake.console, "Notes: "), NoTerminalError);
    CHECK_THROWS_AS(Reveal(fake.console, "Password", "x"), NoTerminalError);
}

TEST_CASE("A terminal without escape sequences reads plain lines, with echo off for secrets")
{
    FakeConsole fake;
    fake.Fake().vt = false;
    fake.Fake().CookedLine("pw").CookedLine("name").CookedLine("YES").CookedLine("9").CookedLine("2");
    StringSecret sink;
    ReadSecret(fake.console, "\x1b[1mPassword:\x1b[0m ", sink);
    CHECK(sink.value == "pw");
    CHECK(ReadLine(fake.console, "Name: ") == "name");
    CHECK(Confirm(fake.console, "Sure?"));
    const std::array<std::string, 3> options{ "a", "b", "c" };
    CHECK(Choose(fake.console, "Which?", options) == 1); // 9 is out of range, then 2
    CHECK(fake.Fake().cookedEcho == std::vector<bool>{ false, true, true, true, true });
    CHECK(fake.Fake().output.starts_with("Password: Name: "));

    CHECK_THROWS_AS(ReadLine(fake.console, "Name: "), InterruptedError); // no more lines
}

TEST_CASE("A confirmed secret is asked again until both entries match")
{
    FakeConsole fake;
    fake.Fake().Type("one\r").Type("two\r").Type("abc\r").Type("abc\r");
    StringSecret out;
    StringSecret scratch;
    ReadSecretConfirmed(fake.console, "New password: ", "Again: ", out, scratch);
    CHECK(out.value == "abc");
    CHECK(scratch.value.empty());
    CHECK(fake.Fake().output.find("The entries do not match, try again.") != std::string::npos);
}

TEST_CASE("A confirmed secret gives up after its attempts")
{
    FakeConsole fake;
    fake.Fake().Type("a\r").Type("b\r").Type("c\r").Type("d\r");
    StringSecret out;
    StringSecret scratch;
    CHECK_THROWS_AS(ReadSecretConfirmed(fake.console, "New: ", "Again: ", out, scratch, 2), Error);
    CHECK(out.value.empty());
    CHECK(scratch.value.empty());
}

TEST_CASE("Interrupting the confirmation clears both sinks")
{
    FakeConsole fake;
    fake.Fake().Type("secret\r").Type("sec\x03");
    StringSecret out;
    StringSecret scratch;
    CHECK_THROWS_AS(ReadSecretConfirmed(fake.console, "New: ", "Again: ", out, scratch), InterruptedError);
    CHECK(out.value.empty());
    CHECK(scratch.value.empty());
}

TEST_CASE("Confirm answers with one key")
{
    FakeConsole fake;
    fake.Fake().Type("x").Type("y");
    CHECK(Confirm(fake.console, "Delete /work?"));
    CHECK(fake.Fake().screen.Row(0) == "Delete /work? [y/N] yes");

    fake.Fake().Type("N");
    CHECK_FALSE(Confirm(fake.console, "Delete?", true));

    fake.Fake().Type("\r");
    CHECK(Confirm(fake.console, "Keep?", true));
    CHECK(fake.Fake().screen.Row(2) == "Keep? [Y/n] yes");

    fake.Fake().Type("\r");
    CHECK_FALSE(Confirm(fake.console, "Delete?"));

    fake.Fake().Type("\x03");
    CHECK_THROWS_AS(Confirm(fake.console, "Delete?"), InterruptedError);
}

TEST_CASE("Choose with the arrows, digits and Enter")
{
    const std::array<std::string, 3> profiles{ "alice", "bob", "carol" };
    FakeConsole fake;
    fake.Fake().Type("\x1b[B").Type("\x1b[B").Type("\r");
    CHECK(Choose(fake.console, "Profile:", profiles) == 2);
    CHECK(fake.Fake().screen.Text() == "Profile: carol"); // the menu collapses to the answer

    fake.Fake().Type("2");
    CHECK(Choose(fake.console, "Profile:", profiles) == 1);

    fake.Fake().Type("\x1b[A").Type("\r"); // wraps around
    CHECK(Choose(fake.console, "Profile:", profiles) == 2);

    fake.Fake().Type("j").Type("\r");
    CHECK(Choose(fake.console, "Profile:", profiles, 1) == 2);

    fake.Fake().Type("\x03");
    CHECK_THROWS_AS(Choose(fake.console, "Profile:", profiles), InterruptedError);

    CHECK_THROWS_AS(Choose(fake.console, "Profile:", std::span<const std::string>()), Error);
}

TEST_CASE("Choose shows a window of a long list")
{
    std::vector<std::string> options;
    for (int i = 0; i < 20; ++i)
    {
        options.push_back("option " + std::to_string(i));
    }
    FakeConsole fake({ 30, 5 });
    fake.Fake().Type("\x1b[F").Timeout().Type("\r");
    CHECK(Choose(fake.console, "Pick:", options) == 19);
    const std::string drawn = fake.Fake().output;
    CHECK(drawn.find("option 19") != std::string::npos);
}

TEST_CASE("ReadLine edits an initial value")
{
    FakeConsole fake;
    fake.Fake().Type("\x7f\x7f\x7f").Type("new\r");
    CHECK(ReadLine(fake.console, "Name: ", "old") == "new");

    fake.Fake().Type("\x03");
    CHECK_THROWS_AS(ReadLine(fake.console, "Name: "), InterruptedError);
}

TEST_CASE("EditText edits several lines")
{
    FakeConsole fake;
    fake.Fake().Type("\x1b[1;5F").Type("\rc").Type("\x04");
    CHECK(EditText(fake.console, "Notes: ", "a\nb") == "a\nb\nc");

    StringSecret sink;
    fake.Fake().Type("!").Type("\x04");
    EditText(fake.console, "Key: ", "line 1\nline 2", sink);
    CHECK(sink.value == "line 1\nline 2!");
    CHECK(fake.Fake().screen.Rows().back().ends_with("Key: ******"));
}

TEST_CASE("Prompts hide a progress bar while they ask")
{
    FakeConsole fake({ 40, 5 });
    ProgressBar bar(fake.console, "Saving", 10);
    bar.Update(5);
    fake.Fake().TakeOutput();
    fake.Fake().Type("y");
    CHECK(Confirm(fake.console, "Continue?"));
    const std::string output = fake.Fake().output;
    const std::size_t question = output.find("Continue?");
    REQUIRE(question != std::string::npos);
    CHECK(output.rfind("Saving", question) == std::string::npos); // erased before the question
    CHECK(output.find("Saving", question) != std::string::npos);  // drawn again after the answer
    bar.Finish();
}

TEST_CASE("A transient prompt leaves nothing on the screen")
{
    FakeConsole fake;
    PromptOptions transient;
    transient.transient = true;
    fake.Fake().Type("x\r");
    CHECK(ReadLine(fake.console, "Name: ", "", transient) == "x");
    CHECK(fake.Fake().screen.Text().empty());

    StringSecret secret;
    SecretOptions hidden;
    hidden.transient = true;
    fake.Fake().Type("pw\r");
    ReadSecret(fake.console, "Password: ", secret, hidden);
    CHECK(secret.value == "pw");
    CHECK(fake.Fake().screen.Text().empty());

    fake.Fake().Type("y");
    CHECK(Confirm(fake.console, "Sure?", false, transient));
    fake.Fake().Type("\r");
    const std::array<std::string, 2> options{ "one", "two" };
    CHECK(Choose(fake.console, "Which?", options, 1, transient) == 1);
    fake.Fake().Type("text").Type("\x04");
    CHECK(EditText(fake.console, "Note: ", "", transient) == "text");
    CHECK(fake.Fake().screen.Text().empty());

    fake.Fake().Type("\x03");
    CHECK_THROWS_AS(ReadLine(fake.console, "Name: ", "", transient), InterruptedError);
    CHECK(fake.Fake().screen.Text().empty());
}

TEST_CASE("A prompt with a timeout gives up when nothing is typed")
{
    FakeConsole fake;
    PromptOptions soon;
    soon.timeout = std::chrono::milliseconds(10);
    fake.Fake().Type("half").Timeout();
    CHECK_THROWS_AS(ReadLine(fake.console, "Name: ", "", soon), TimeoutError);

    StringSecret secret;
    SecretOptions hidden;
    hidden.timeout = std::chrono::milliseconds(10);
    fake.Fake().Type("pw").Timeout();
    CHECK_THROWS_AS(ReadSecret(fake.console, "Password: ", secret, hidden), TimeoutError);
    CHECK(secret.value.empty()); // cleared

    fake.Fake().Timeout();
    CHECK_THROWS_AS(Confirm(fake.console, "Sure?", false, soon), TimeoutError);
    const std::array<std::string, 2> options{ "one", "two" };
    fake.Fake().Timeout();
    CHECK_THROWS_AS(Choose(fake.console, "Which?", options, 0, soon), TimeoutError);
    fake.Fake().Timeout();
    CHECK_THROWS_AS(EditText(fake.console, "Note: ", "", soon), TimeoutError);
}
