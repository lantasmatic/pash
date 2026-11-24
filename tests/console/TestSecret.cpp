#include "FakeTerminal.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash::console;
using pash::console::test::FakeConsole;

TEST_CASE("Mask hides the length of a value")
{
    CHECK(Mask("a") == "******");
    CHECK(Mask("a very long passphrase indeed") == "******");
    CHECK(Mask("").empty());
}

TEST_CASE("SecretsEqual compares whole secrets")
{
    CHECK(SecretsEqual("hunter2", "hunter2"));
    CHECK_FALSE(SecretsEqual("hunter2", "hunter3"));
    CHECK_FALSE(SecretsEqual("hunter2", "hunter"));
    CHECK(SecretsEqual("", ""));
}

TEST_CASE("SecretSinkFor fills an algo::SecureString without the console depending on algo")
{
    pash::algo::SecureString password;
    SecretSinkFor sink(password);
    sink.Append("ab");
    sink.Append("c");
    CHECK(password.View() == "abc");
    CHECK(sink.Size() == 3);
    sink.Truncate(2);
    CHECK(sink.View() == "ab");
    sink.Clear();
    CHECK(password.Empty());

    FakeConsole fake;
    fake.Fake().Type("correct horse\r");
    ReadSecret(fake.console, "Master password: ", sink);
    CHECK(password.View() == "correct horse");
}

TEST_CASE("Reveal shows a secret in the alternate screen and leaves no trace of it")
{
    FakeConsole fake;
    fake.Fake().Write("before\r\n");
    fake.Fake().Type("x");
    Reveal(fake.console, "Password", "hunter2");
    const std::string output = fake.Fake().output;
    CHECK(output.find("\x1b[?1049h") < output.find("hunter2"));
    CHECK(output.find("hunter2") < output.find("\x1b[?1049l"));
    CHECK_FALSE(fake.Fake().screen.AltScreen());
    CHECK(fake.Fake().screen.Text() == "before");
    CHECK(fake.Fake().screen.Scrollback().empty());
    CHECK(fake.Fake().rawDepth == 0);
}

TEST_CASE("Reveal escapes control characters and returns after the timeout")
{
    FakeConsole fake;
    fake.Fake().Timeout();
    Reveal(fake.console, "Key", "a\x1b]52;c;eA==\x07");
    const std::string output = fake.Fake().output;
    CHECK(output.find("a^[]52;c;eA==^G") != std::string::npos);
    CHECK(output.find("\x1b]52") == std::string::npos);
}
