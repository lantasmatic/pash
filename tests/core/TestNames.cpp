#include <pash/core/Error.h>
#include <pash/core/Names.h>

#include <doctest/doctest.h>

#include <string_view>

using namespace pash;
using core::InvalidName;
using core::InvalidValue;

TEST_CASE("UTF-8 validation follows RFC 3629")
{
    using core::IsValidUtf8;
    CHECK(IsValidUtf8(""));
    CHECK(IsValidUtf8("plain ascii"));
    CHECK(IsValidUtf8("caf\xC3\xA9"));              // é
    CHECK(IsValidUtf8("\xE4\xB8\xAD\xE6\x96\x87")); // 中文
    CHECK(IsValidUtf8("\xF0\x9F\x94\x91"));         // U+1F511
    CHECK(IsValidUtf8("\xF4\x8F\xBF\xBF"));         // U+10FFFF, the last code point
    CHECK(IsValidUtf8("\xEF\xBF\xBD"));             // U+FFFD

    CHECK_FALSE(IsValidUtf8("\xC0\xAF"));         // overlong '/'
    CHECK_FALSE(IsValidUtf8("\xC1\xBF"));         // overlong
    CHECK_FALSE(IsValidUtf8("\xE0\x80\xAF"));     // overlong
    CHECK_FALSE(IsValidUtf8("\xF0\x80\x80\xAF")); // overlong
    CHECK_FALSE(IsValidUtf8("\xED\xA0\x80"));     // surrogate U+D800
    CHECK_FALSE(IsValidUtf8("\xED\xBF\xBF"));     // surrogate U+DFFF
    CHECK_FALSE(IsValidUtf8("\xF4\x90\x80\x80")); // U+110000
    CHECK_FALSE(IsValidUtf8("\xF5\x80\x80\x80"));
    CHECK_FALSE(IsValidUtf8("\xC3"));      // truncated
    CHECK_FALSE(IsValidUtf8("a\xE4\xB8")); // truncated
    CHECK_FALSE(IsValidUtf8("\x80"));      // lone continuation byte
    CHECK_FALSE(IsValidUtf8("\xC3\x28"));  // bad continuation byte
    CHECK_FALSE(IsValidUtf8("\xFF"));
    CHECK_FALSE(IsValidUtf8("\xB2\xE2\xCA\xD4")); // "测试" in GBK, as an old Windows console might write it
}

TEST_CASE("node names")
{
    using core::ValidateNodeName;
    CHECK_NOTHROW(ValidateNodeName("github"));
    CHECK_NOTHROW(ValidateNodeName("my bank (old)"));
    CHECK_NOTHROW(ValidateNodeName("caf\xC3\xA9"));
    CHECK_NOTHROW(ValidateNodeName("1")); // only field names reserve numbers
    CHECK_NOTHROW(ValidateNodeName("..."));

    CHECK_THROWS_WITH_AS(ValidateNodeName(""), "a name must not be empty", InvalidName);
    CHECK_THROWS_AS(ValidateNodeName("."), InvalidName);
    CHECK_THROWS_AS(ValidateNodeName(".."), InvalidName);
    CHECK_THROWS_WITH_AS(ValidateNodeName("a/b"), "invalid name 'a/b': it must not contain '/'", InvalidName);
    CHECK_THROWS_AS(ValidateNodeName("tab\there"), InvalidName);
    CHECK_THROWS_AS(ValidateNodeName("line\n"), InvalidName);
    CHECK_THROWS_AS(ValidateNodeName("del\x7F"), InvalidName);
    CHECK_THROWS_AS(ValidateNodeName("nel\xC2\x85"), InvalidName); // U+0085, a C1 control
    CHECK_THROWS_AS(ValidateNodeName("\xC3"), InvalidName);
    // Control characters in messages are escaped, so a name cannot drive the terminal.
    CHECK_THROWS_WITH_AS(ValidateNodeName("bad\x1b[31m"),
                         "invalid name 'bad\\x1b[31m': it contains a control character", InvalidName);
}

TEST_CASE("field names reserve numbers, which address fields by position")
{
    using core::ValidateFieldName;
    CHECK_NOTHROW(ValidateFieldName("password"));
    CHECK_NOTHROW(ValidateFieldName("a/b"));
    CHECK_NOTHROW(ValidateFieldName("#notes"));
    CHECK_NOTHROW(ValidateFieldName("#"));
    CHECK_NOTHROW(ValidateFieldName("#1"));
    CHECK_NOTHROW(ValidateFieldName("2fa"));
    CHECK_NOTHROW(ValidateFieldName("1 "));
    CHECK_NOTHROW(ValidateFieldName("-1"));

    CHECK_THROWS_AS(ValidateFieldName(""), InvalidName);
    CHECK_THROWS_WITH_AS(ValidateFieldName("1"), "invalid field name '1': a number addresses a field by position",
                         InvalidName);
    CHECK_THROWS_AS(ValidateFieldName("007"), InvalidName);
    CHECK_THROWS_AS(ValidateFieldName("tab\t"), InvalidName);
    CHECK_THROWS_AS(ValidateFieldName("\xFF"), InvalidName);

    CHECK(core::IsFieldIndexSelector("0"));
    CHECK(core::IsFieldIndexSelector("007"));
    CHECK_FALSE(core::IsFieldIndexSelector(""));
    CHECK_FALSE(core::IsFieldIndexSelector("#1"));
    CHECK_FALSE(core::IsFieldIndexSelector("1a"));
    CHECK_FALSE(core::IsFieldIndexSelector("-1"));
    CHECK_FALSE(core::IsFieldIndexSelector("\xD9\xA1")); // ARABIC-INDIC DIGIT ONE is not ASCII

    CHECK(core::ParseFieldIndex("0") == 0u);
    CHECK(core::ParseFieldIndex("007") == 7u);
    CHECK_FALSE(core::ParseFieldIndex("x"));
    CHECK_FALSE(core::ParseFieldIndex("99999999999999999999999999"));
}

TEST_CASE("field values allow line breaks and tabs but no other controls, and are never quoted")
{
    using core::ValidateFieldValue;
    CHECK_NOTHROW(ValidateFieldValue(""));
    CHECK_NOTHROW(ValidateFieldValue("multi\nline\r\nand\ttab"));
    CHECK_NOTHROW(ValidateFieldValue("\xE4\xB8\xAD & <x> \"q\""));

    CHECK_THROWS_AS(ValidateFieldValue(std::string_view("nul\0", 4)), InvalidValue);
    CHECK_THROWS_AS(ValidateFieldValue("esc\x1b"), InvalidValue);
    CHECK_THROWS_AS(ValidateFieldValue("del\x7F"), InvalidValue);
    CHECK_THROWS_AS(ValidateFieldValue("csi\xC2\x9B"), InvalidValue);
    CHECK_THROWS_WITH_AS(ValidateFieldValue("s3cret\xFF"), "the value is not valid UTF-8", InvalidValue);
    CHECK_THROWS_WITH_AS(ValidateFieldValue("s3cret\x01"),
                         "the value contains a control character other than tab or a line break", InvalidValue);
}

TEST_CASE("sensitivity is guessed from the field name")
{
    using core::GuessSensitive;
    for (const std::string_view name : { "password", "Password", "PASSWD", "pwd", "PIN code", "api_token",
                                         "client secret", "Key", "ssh-key", "shipping" })
    {
        CAPTURE(name);
        CHECK(GuessSensitive(name));
    }
    for (const std::string_view name : { "username", "email", "url", "notes", "" })
    {
        CAPTURE(name);
        CHECK_FALSE(GuessSensitive(name));
    }
}
