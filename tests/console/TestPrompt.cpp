#include <pash/console/Prompt.h>
#include <pash/console/Text.h>

#include <doctest/doctest.h>

#include <cstdio>
#include <ctime>
#include <string>

using namespace pash::console;

namespace
{

PromptValues Values()
{
    PromptValues values;
    values.user = "alice";
    values.host = "box.example.org";
    values.cwd = "/work/github";
    return values;
}

// What the platform's local time says, formatted with a pattern of two-digit fields.
std::string Expected(std::chrono::system_clock::time_point when, const char* format)
{
    const std::time_t time = std::chrono::system_clock::to_time_t(when);
    char buffer[64];
    std::strftime(buffer, sizeof(buffer), format, std::localtime(&time));
    return buffer;
}

} // namespace

TEST_CASE("PS1 shows the user, host and directory")
{
    PromptValues values = Values();
    CHECK(ExpandPrompt("\\u@\\h:\\w\\$ ", values, true) == "alice@box:/work/github$ ");
    CHECK(ExpandPrompt("\\H", values, true) == "box.example.org");
    CHECK(ExpandPrompt("\\W", values, true) == "github");
    CHECK(ExpandPrompt("\\s", values, true) == "pash");

    values.cwd = "/";
    CHECK(ExpandPrompt("\\w \\W", values, true) == "/ /");

    values.cwd = "/work/github/";
    CHECK(ExpandPrompt("\\W", values, true) == "github");
}

TEST_CASE("PS1 abbreviates the home directory")
{
    PromptValues values = Values();
    values.home = "/work";
    CHECK(ExpandPrompt("\\w", values, true) == "~/github");
    CHECK(ExpandPrompt("\\W", values, true) == "github");

    values.cwd = "/work";
    CHECK(ExpandPrompt("\\w \\W", values, true) == "~ ~");

    values.cwd = "/workshop";
    CHECK(ExpandPrompt("\\w", values, true) == "/workshop");
}

TEST_CASE("PS1 shows the date and time without the locale")
{
    PromptValues values = Values();
    values.now = std::chrono::system_clock::now();
    CHECK(ExpandPrompt("\\t", values, true) == Expected(values.now, "%H:%M:%S"));
    CHECK(ExpandPrompt("\\T", values, true) == Expected(values.now, "%I:%M:%S"));
    CHECK(ExpandPrompt("\\A", values, true) == Expected(values.now, "%H:%M"));
    CHECK(ExpandPrompt("\\@", values, true) == Expected(values.now, "%I:%M %p"));
    CHECK(ExpandPrompt("\\d", values, true) == Expected(values.now, "%a %b %d"));
}

TEST_CASE("PS1 character escapes")
{
    const PromptValues values = Values();
    CHECK(ExpandPrompt("a\\nb", values, true) == "a\nb");
    CHECK(ExpandPrompt("\\e[1m", values, true) == "\x1b[1m");
    CHECK(ExpandPrompt("\\a", values, true) == "\a");
    CHECK(ExpandPrompt("\\\\", values, true) == "\\");
    CHECK(ExpandPrompt("\\101\\33[0m", values, true) == "A\x1b[0m");
    CHECK(ExpandPrompt("\\1012", values, true) == "A2"); // at most three octal digits
    CHECK(ExpandPrompt("a\\", values, true) == "a\\");
    CHECK(ExpandPrompt("\\q", values, true) == "\\q"); // unknown: kept, as in bash
}

TEST_CASE("PS1 marks the parts that take no space")
{
    const PromptValues values = Values();
    const std::string prompt = ExpandPrompt("\\[\\e[32m\\]\\u\\[\\e[0m\\]> ", values, true);
    CHECK(prompt == "\x01\x1b[32m\x02"
                    "alice\x01\x1b[0m\x02> ");
    CHECK(DisplayWidth(prompt) == 7);
}

TEST_CASE("PS1 without color loses its SGR sequences but nothing else")
{
    const PromptValues values = Values();
    const std::string plain = ExpandPrompt("\\[\\e[32m\\]\\u\\[\\e[0m\\]> ", values, false);
    CHECK(plain == "\x01\x02"
                   "alice\x01\x02> ");
    CHECK(DisplayWidth(plain) == 7);
    CHECK(ExpandPrompt("\\[\\e]0;title\\a\\]x", values, false) == "\x01\x1b]0;title\x07\x02x");
}

TEST_CASE("PS1 values cannot drive the terminal")
{
    PromptValues values = Values();
    values.cwd = "/evil\x1b]52;c;AAAA\x07";
    CHECK(ExpandPrompt("\\w", values, true) == "/evil^[]52;c;AAAA^G");
    values.user = "bad\nname";
    CHECK(ExpandPrompt("\\u", values, true) == "bad^Jname");
}

TEST_CASE("PS1 escapes defined by the application")
{
    PromptValues values = Values();
    values.extra = [](char letter) -> std::optional<std::string> {
        if (letter == 'p')
        {
            return "profile";
        }
        return std::nullopt;
    };
    CHECK(ExpandPrompt("\\p \\q", values, true) == "profile \\q");
    CHECK(ExpandPrompt("\\u", values, true) == "alice"); // built-in escapes come first
}
