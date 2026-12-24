#include <pash/console/Text.h>

#include <doctest/doctest.h>

#include <string>

using namespace pash::console;

TEST_CASE("DecodeUtf8 decodes every length")
{
    CHECK(DecodeUtf8("a").codepoint == U'a');
    CHECK(DecodeUtf8("a").length == 1);
    CHECK(DecodeUtf8("\xC3\xA9").codepoint == 0xE9);
    CHECK(DecodeUtf8("\xC3\xA9").length == 2);
    CHECK(DecodeUtf8("\xE4\xB8\xAD").codepoint == 0x4E2D);
    CHECK(DecodeUtf8("\xE4\xB8\xAD").length == 3);
    CHECK(DecodeUtf8("\xF0\x9F\x98\x80").codepoint == 0x1F600);
    CHECK(DecodeUtf8("\xF0\x9F\x98\x80").length == 4);
    CHECK(DecodeUtf8("").length == 0);
}

TEST_CASE("DecodeUtf8 turns malformed input into U+FFFD one byte at a time")
{
    for (const std::string_view bad :
         { std::string_view("\xC0\xAF"), std::string_view("\xED\xA0\x80"), std::string_view("\xF4\x90\x80\x80"),
           std::string_view("\xE4\xB8"), std::string_view("\x80"), std::string_view("\xFF"),
           std::string_view("\xE4"
                            "a") })
    {
        const Utf8Char decoded = DecodeUtf8(bad);
        CHECK(decoded.codepoint == kReplacementCharacter);
        CHECK(decoded.length == 1);
    }
}

TEST_CASE("AppendUtf8 encodes and replaces what cannot be encoded")
{
    std::string text;
    AppendUtf8(text, U'a');
    AppendUtf8(text, 0xE9);
    AppendUtf8(text, 0x4E2D);
    AppendUtf8(text, 0x1F600);
    CHECK(text == "a\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80");

    std::string invalid;
    AppendUtf8(invalid, 0xD800);
    AppendUtf8(invalid, 0x110000);
    CHECK(invalid == "\xEF\xBF\xBD\xEF\xBF\xBD");
}

TEST_CASE("IsValidUtf8")
{
    CHECK(IsValidUtf8(""));
    CHECK(IsValidUtf8("plain ascii"));
    CHECK(IsValidUtf8("\xE4\xB8\xAD\xE6\x96\x87 \xEF\xBF\xBD"));
    CHECK_FALSE(IsValidUtf8("\xE4\xB8"));
    CHECK_FALSE(IsValidUtf8("\xC0\x80"));
}

TEST_CASE("CodepointWidth counts cells as wcwidth-based terminals do")
{
    CHECK(CodepointWidth(U'a') == 1);
    CHECK(CodepointWidth(0xE9) == 1);
    CHECK(CodepointWidth(0x00AD) == 1); // soft hyphen
    CHECK(CodepointWidth(0x0301) == 0); // combining acute accent
    CHECK(CodepointWidth(0x200D) == 0); // zero width joiner
    CHECK(CodepointWidth(0xFE0F) == 0); // variation selector 16
    CHECK(CodepointWidth(0x1160) == 0); // Hangul medial vowel filler
    CHECK(CodepointWidth(0x302A) == 0); // combining ideographic tone mark: wide, but a mark
    CHECK(CodepointWidth(0x4E2D) == 2);
    CHECK(CodepointWidth(0x3000) == 2); // ideographic space
    CHECK(CodepointWidth(0xFF21) == 2); // fullwidth A
    CHECK(CodepointWidth(0x1F600) == 2);
    CHECK(CodepointWidth(0x1B) == 0);
    CHECK(CodepointWidth(0x9B) == 0);
    CHECK(std::string(UnicodeVersion()) == "15.1.0");
}

TEST_CASE("EscapeSequenceLength recognises CSI, OSC and short escapes")
{
    CHECK(EscapeSequenceLength("x") == 0);
    CHECK(EscapeSequenceLength("\x1b") == 1);
    CHECK(EscapeSequenceLength("\x1b[A") == 3);
    CHECK(EscapeSequenceLength("\x1b[1;5Cmore") == 6);
    CHECK(EscapeSequenceLength("\x1b]0;title\x07rest") == 10);
    CHECK(EscapeSequenceLength("\x1b]8;;url\x1b\\rest") == 10);
    CHECK(EscapeSequenceLength("\x1b(Bx") == 3);
    CHECK(EscapeSequenceLength("\x1b[1;") == 4); // unterminated: to the end
}

TEST_CASE("DisplayWidth skips escape sequences and zero-width regions")
{
    CHECK(DisplayWidth("abc") == 3);
    CHECK(DisplayWidth("\xE4\xB8\xAD\xE6\x96\x87") == 4);
    CHECK(DisplayWidth("\x1b[1;31mred\x1b[0m") == 3);
    CHECK(DisplayWidth("\x1b]0;title\x07x") == 1);
    CHECK(DisplayWidth("\x1b]8;;http://x\x1b\\link\x1b]8;;\x1b\\") == 4);
    CHECK(DisplayWidth("\x01\x1b[32m\x02> ") == 2);
    CHECK(DisplayWidth("\x01hidden\x02shown") == 5);
    CHECK(DisplayWidth("e\xCC\x81") == 1);
}

TEST_CASE("Clusters keep marks, joiners and flags together")
{
    const std::string accented = "e\xCC\x81x";
    CHECK(NextCluster(accented, 0) == 3);
    CHECK(NextCluster(accented, 3) == 4);
    CHECK(PrevCluster(accented, 4) == 3);
    CHECK(PrevCluster(accented, 3) == 0);

    const std::string family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7";
    CHECK(NextCluster(family, 0) == family.size());
    CHECK(PrevCluster(family, family.size()) == 0);

    const std::string flags = "\xF0\x9F\x87\xA8\xF0\x9F\x87\xB3\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8";
    CHECK(NextCluster(flags, 0) == 8);
    CHECK(NextCluster(flags, 8) == 16);
    CHECK(PrevCluster(flags, 16) == 8);

    const std::string lines = "a\nb";
    CHECK(NextCluster(lines, 1) == 2);
    CHECK(PrevCluster(lines, 2) == 1);
    CHECK(PrevCluster(lines, 3) == 2);
    CHECK(NextCluster(lines, 3) == 3);
    CHECK(PrevCluster(lines, 0) == 0);
}

TEST_CASE("FitWidth cuts between characters")
{
    CHECK(FitWidth("\xE4\xB8\xAD\xE6\x96\x87\xE5\xAD\x97", 5) == "\xE4\xB8\xAD\xE6\x96\x87");
    CHECK(FitWidth("abc", 5) == "abc");
    CHECK(FitWidth("abc", 0) == "");
    CHECK(FitWidth("e\xCC\x81"
                   "f",
                   1) == "e\xCC\x81");
}

TEST_CASE("StripEscapes removes sequences and markers")
{
    CHECK(StripEscapes("\x01\x1b[1m\x02"
                       "bold\x01\x1b[0m\x02") == "bold");
    CHECK(StripEscapes("plain") == "plain");
}

TEST_CASE("EscapeControls makes untrusted text harmless")
{
    CHECK(EscapeControls("a\x1b]52;c;SGVsbG8=\x07") == "a^[]52;c;SGVsbG8=^G");
    CHECK(EscapeControls("tab\there\nline") == "tab^Ihere^Jline");
    CHECK(EscapeControls("tab\there\nline", true) == "tab\there\nline");
    CHECK(EscapeControls("\xC2\x9B"
                         "1m") == "\\u009b1m");
    CHECK(EscapeControls("\xFF") == "\\xff");
    CHECK(EscapeControls("\x7f") == "^?");
    CHECK(EscapeControls("\xE4\xB8\xAD\xE6\x96\x87") == "\xE4\xB8\xAD\xE6\x96\x87");
}

TEST_CASE("FindUrl locates HTTP(S) links in prose by byte offset")
{
    const std::string_view text = "参见 (HtTpS://例子.org:8080/a(b)?q=1&x=2#part).\n'http://[::1]/login'!";
    const auto first = FindUrl(text);
    REQUIRE(first.position != std::string_view::npos);
    CHECK(text.substr(first.position, first.length) == "HtTpS://例子.org:8080/a(b)?q=1&x=2#part");
    const auto next = FindUrl(text, first.position + first.length);
    REQUIRE(next.position != std::string_view::npos);
    CHECK(text.substr(next.position, next.length) == "http://[::1]/login");
    CHECK(FindUrl(text, next.position + next.length).length == 0);
    CHECK(FindUrl("abcHTTP://host foo_https://host ftp://host www.example.org").length == 0);
    CHECK(FindUrl("http:// https:///path http://:80 https://?q http://user@/").length == 0);
    CHECK(FindUrl(std::string(100000, 'h') + " https://localhost").position == 100001);
}
