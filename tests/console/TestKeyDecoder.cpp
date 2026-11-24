#include <pash/console/KeyDecoder.h>
#include <pash/console/Text.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace pash::console;

namespace
{

std::vector<KeyEvent> Decode(std::string_view bytes, KeyDecoderOptions options = {})
{
    KeyDecoder decoder(options);
    decoder.Feed(bytes);
    decoder.Flush();
    std::vector<KeyEvent> events;
    while (auto event = decoder.Next())
    {
        events.push_back(*event);
    }
    return events;
}

KeyEvent One(std::string_view bytes, KeyDecoderOptions options = {})
{
    const std::vector<KeyEvent> events = Decode(bytes, options);
    REQUIRE(events.size() == 1);
    return events.front();
}

constexpr std::uint8_t Shift = Modifier::Shift;
constexpr std::uint8_t Alt = Modifier::Alt;
constexpr std::uint8_t Ctrl = Modifier::Ctrl;

} // namespace

TEST_CASE("Printable characters and UTF-8")
{
    const std::vector<KeyEvent> events = Decode("aZ \xE4\xB8\xAD\xF0\x9F\x98\x80");
    REQUIRE(events.size() == 5);
    CHECK(events[0] == KeyEvent::Char(U'a'));
    CHECK(events[1] == KeyEvent::Char(U'Z'));
    CHECK(events[2] == KeyEvent::Char(U' '));
    CHECK(events[3] == KeyEvent::Char(0x4E2D));
    CHECK(events[4] == KeyEvent::Char(0x1F600));
}

TEST_CASE("A UTF-8 character split between reads waits for its end")
{
    KeyDecoder decoder;
    decoder.Feed("\xE4");
    CHECK_FALSE(decoder.Next());
    CHECK(decoder.Pending());
    decoder.Feed("\xB8\xAD");
    CHECK(decoder.Next() == KeyEvent::Char(0x4E2D));
    CHECK_FALSE(decoder.Pending());
}

TEST_CASE("Invalid UTF-8 becomes U+FFFD and decoding resumes at the next byte")
{
    const std::vector<KeyEvent> events = Decode("\xE4"
                                                "a\xFF");
    REQUIRE(events.size() == 3);
    CHECK(events[0] == KeyEvent::Char(kReplacementCharacter));
    CHECK(events[1] == KeyEvent::Char(U'a'));
    CHECK(events[2] == KeyEvent::Char(kReplacementCharacter));

    // Truncated at the end, then flushed.
    CHECK(Decode("\xE4\xB8").size() == 2);
}

TEST_CASE("Control characters become keys")
{
    CHECK(One("\x01") == KeyEvent::Char(U'a', Ctrl));
    CHECK(One("\x1a") == KeyEvent::Char(U'z', Ctrl));
    CHECK(One("\r") == KeyEvent::Of(Key::Enter));
    CHECK(One("\n") == KeyEvent::Of(Key::Enter));
    CHECK(One("\t") == KeyEvent::Of(Key::Tab));
    CHECK(One("\x7f") == KeyEvent::Of(Key::Backspace));
    CHECK(One("\x08") == KeyEvent::Of(Key::Backspace, Ctrl));
    CHECK(One(std::string_view("\0", 1)) == KeyEvent::Char(U' ', Ctrl));
    CHECK(One("\x1c") == KeyEvent::Char(U'\\', Ctrl));
    CHECK(One("\x1d") == KeyEvent::Char(U']', Ctrl));
    CHECK(One("\x1e") == KeyEvent::Char(U'^', Ctrl));
    CHECK(One("\x1f") == KeyEvent::Char(U'_', Ctrl));
}

TEST_CASE("The terminal's erase character is Backspace")
{
    KeyDecoderOptions options;
    options.erase = '\x08'; // stty erase ^H
    CHECK(One("\x08", options) == KeyEvent::Of(Key::Backspace));
    CHECK(One("\x7f", options) == KeyEvent::Of(Key::Backspace));
}

TEST_CASE("Escape alone, Alt and Ctrl+Alt")
{
    CHECK(One("\x1b") == KeyEvent::Of(Key::Escape));
    CHECK(One("\x1b"
              "b") == KeyEvent::Char(U'b', Alt));
    CHECK(One("\x1b"
              "B") == KeyEvent::Char(U'B', Alt));
    CHECK(One("\x1b\x7f") == KeyEvent::Of(Key::Backspace, Alt));
    CHECK(One("\x1b\r") == KeyEvent::Of(Key::Enter, Alt));
    CHECK(One("\x1b\x01") == KeyEvent::Char(U'a', Ctrl | Alt));
    CHECK(One("\x1b\xE4\xB8\xAD") == KeyEvent::Char(0x4E2D, Alt));
    CHECK(One("\x1b[") == KeyEvent::Char(U'[', Alt));
    CHECK(One("\x1bO") == KeyEvent::Char(U'O', Alt));

    const std::vector<KeyEvent> twice = Decode("\x1b\x1b");
    REQUIRE(twice.size() == 2);
    CHECK(twice[0] == KeyEvent::Of(Key::Escape));
    CHECK(twice[1] == KeyEvent::Of(Key::Escape));
}

TEST_CASE("A lone ESC waits for the timeout")
{
    KeyDecoder decoder;
    decoder.Feed("\x1b");
    CHECK_FALSE(decoder.Next());
    CHECK(decoder.Pending());
    decoder.Flush();
    CHECK(decoder.Next() == KeyEvent::Of(Key::Escape));
}

TEST_CASE("Cursor and editing keys in every common form")
{
    struct Case
    {
        std::string_view bytes;
        KeyEvent key;
    };

    const Case cases[] = {
        { "\x1b[A", KeyEvent::Of(Key::Up) },
        { "\x1b[B", KeyEvent::Of(Key::Down) },
        { "\x1b[C", KeyEvent::Of(Key::Right) },
        { "\x1b[D", KeyEvent::Of(Key::Left) },
        { "\x1bOA", KeyEvent::Of(Key::Up) },
        { "\x1bOD", KeyEvent::Of(Key::Left) },
        { "\x1b[1;5C", KeyEvent::Of(Key::Right, Ctrl) },
        { "\x1b[1;5D", KeyEvent::Of(Key::Left, Ctrl) },
        { "\x1b[1;3D", KeyEvent::Of(Key::Left, Alt) },
        { "\x1b[1;9D", KeyEvent::Of(Key::Left, Alt) }, // iTerm2's meta bit
        { "\x1b[1;2A", KeyEvent::Of(Key::Up, Shift) },
        { "\x1b[1;6C", KeyEvent::Of(Key::Right, Ctrl | Shift) },
        { "\x1b[1;7C", KeyEvent::Of(Key::Right, Ctrl | Alt) },
        { "\x1b[5C", KeyEvent::Of(Key::Right, Ctrl) },
        { "\x1bOc", KeyEvent::Of(Key::Right, Ctrl) },   // rxvt
        { "\x1b[c", KeyEvent::Of(Key::Right, Shift) },  // rxvt
        { "\x1b\x1b[D", KeyEvent::Of(Key::Left, Alt) }, // macOS Terminal's Option+Left
        { "\x1b\x1bOC", KeyEvent::Of(Key::Right, Alt) },
        { "\x1b[H", KeyEvent::Of(Key::Home) },
        { "\x1b[F", KeyEvent::Of(Key::End) },
        { "\x1bOH", KeyEvent::Of(Key::Home) },
        { "\x1bOF", KeyEvent::Of(Key::End) },
        { "\x1b[1~", KeyEvent::Of(Key::Home) },
        { "\x1b[4~", KeyEvent::Of(Key::End) },
        { "\x1b[7~", KeyEvent::Of(Key::Home) },
        { "\x1b[8~", KeyEvent::Of(Key::End) },
        { "\x1b[1;5H", KeyEvent::Of(Key::Home, Ctrl) },
        { "\x1b[1;5F", KeyEvent::Of(Key::End, Ctrl) },
        { "\x1b[2~", KeyEvent::Of(Key::Insert) },
        { "\x1b[3~", KeyEvent::Of(Key::Delete) },
        { "\x1b[3;5~", KeyEvent::Of(Key::Delete, Ctrl) },
        { "\x1b[3^", KeyEvent::Of(Key::Delete, Ctrl) }, // rxvt
        { "\x1b[5~", KeyEvent::Of(Key::PageUp) },
        { "\x1b[6~", KeyEvent::Of(Key::PageDown) },
        { "\x1b[Z", KeyEvent::Of(Key::Tab, Shift) },
        { "\x1bOP", KeyEvent::Of(Key::F1) },
        { "\x1bOS", KeyEvent::Of(Key::F4) },
        { "\x1b[1;5P", KeyEvent::Of(Key::F1, Ctrl) },
        { "\x1b[11~", KeyEvent::Of(Key::F1) },
        { "\x1b[15~", KeyEvent::Of(Key::F5) },
        { "\x1b[17~", KeyEvent::Of(Key::F6) },
        { "\x1b[24~", KeyEvent::Of(Key::F12) },
        { "\x1b[15;2~", KeyEvent::Of(Key::F5, Shift) },
        { "\x1b[[A", KeyEvent::Of(Key::F1) }, // the Linux console
        { "\x1b[[E", KeyEvent::Of(Key::F5) },
        { "\x1bOM", KeyEvent::Of(Key::Enter) },
        { "\x1bOp", KeyEvent::Char(U'0') },
        { "\x1bOk", KeyEvent::Char(U'+') },
    };
    for (const Case& test : cases)
    {
        CAPTURE(ToString(test.key));
        CHECK(One(test.bytes) == test.key);
    }
}

TEST_CASE("CSI u and modifyOtherKeys report keys by code point")
{
    CHECK(One("\x1b[97;5u") == KeyEvent::Char(U'a', Ctrl));
    CHECK(One("\x1b[97;2u") == KeyEvent::Char(U'A'));
    CHECK(One("\x1b[13;3u") == KeyEvent::Of(Key::Enter, Alt));
    CHECK(One("\x1b[127;5u") == KeyEvent::Of(Key::Backspace, Ctrl));
    CHECK(One("\x1b[27;5;105~") == KeyEvent::Char(U'i', Ctrl));
    CHECK(Decode("\x1b[57399u").empty()); // kitty's keypad keys: no character
}

TEST_CASE("Unknown and private sequences are dropped, not typed")
{
    const std::vector<KeyEvent> events = Decode("\x1b[200x\x1b[<0;10;5M\x1b[?1;2c\x1b[99~a");
    REQUIRE(events.size() == 1);
    CHECK(events[0] == KeyEvent::Char(U'a'));
}

TEST_CASE("An escape sequence split between reads")
{
    KeyDecoder decoder;
    decoder.Feed("\x1b[1;");
    CHECK_FALSE(decoder.Next());
    CHECK(decoder.Pending());
    decoder.Feed("5C");
    CHECK(decoder.Next() == KeyEvent::Of(Key::Right, Ctrl));

    // An incomplete sequence that never completes is dropped.
    decoder.Feed("\x1b[1;5");
    decoder.Flush();
    CHECK_FALSE(decoder.Next());
    CHECK_FALSE(decoder.Pending());
}

TEST_CASE("Bracketed paste arrives as one event with normalised line breaks")
{
    const KeyEvent paste = One("\x1b[200~hello\r\nworld\rend\x1b[201~");
    CHECK(paste.key == Key::Paste);
    CHECK(paste.text == "hello\nworld\nend");

    // Escapes inside a paste are text, not keys.
    CHECK(One("\x1b[200~a\x1b"
              "b\x1b[201~")
              .text == "a\x1b"
                       "b");
}

TEST_CASE("A paste split between reads, even inside its end marker")
{
    KeyDecoder decoder;
    decoder.Feed("\x1b[200~ab\x1b[2");
    CHECK_FALSE(decoder.Next());
    CHECK(decoder.InPaste());
    decoder.Feed("01~c");
    const auto paste = decoder.Next();
    REQUIRE(paste);
    CHECK(paste->text == "ab");
    CHECK(decoder.Next() == KeyEvent::Char(U'c'));
    CHECK_FALSE(decoder.InPaste());
}

TEST_CASE("A paste is capped without cutting a character")
{
    KeyDecoderOptions options;
    options.maxPaste = 4;
    CHECK(One("\x1b[200~abcdef\x1b[201~", options).text == "abcd");
    CHECK(One("\x1b[200~\xE4\xB8\xAD\xE4\xB8\xAD\x1b[201~", options).text == "\xE4\xB8\xAD");
}

TEST_CASE("An unterminated paste is delivered when flushed")
{
    CHECK(One("\x1b[200~partial").text == "partial");
}

TEST_CASE("Reset forgets everything")
{
    KeyDecoder decoder;
    decoder.Feed("ab\x1b[200~secret");
    decoder.Reset();
    CHECK_FALSE(decoder.Next());
    CHECK_FALSE(decoder.Pending());
    decoder.Feed("c");
    CHECK(decoder.Next() == KeyEvent::Char(U'c'));
}

TEST_CASE("ToString names keys")
{
    CHECK(ToString(KeyEvent::Of(Key::Left, Ctrl)) == "Ctrl+Left");
    CHECK(ToString(KeyEvent::Of(Key::Right, Ctrl | Alt | Shift)) == "Ctrl+Alt+Shift+Right");
    CHECK(ToString(KeyEvent::Char(U'a', Alt)) == "Alt+a");
    CHECK(ToString(KeyEvent::Char(U' ', Ctrl)) == "Ctrl+Space");
    CHECK(ToString(KeyEvent::Char(0x4E2D)) == "\xE4\xB8\xAD");
    CHECK(ToString(KeyEvent::Of(Key::F12)) == "F12");
    KeyEvent paste = KeyEvent::Of(Key::Paste);
    paste.text = "abc";
    CHECK(ToString(paste) == "Paste(3 bytes)");
}
