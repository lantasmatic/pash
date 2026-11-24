#include "Tokenizer.h"

#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;

namespace
{

using Words = std::vector<std::string>;

ResultLookup Results(std::vector<std::string> values)
{
    return [values](std::size_t n) -> std::optional<std::string> {
        if (n == 0 || n > values.size())
        {
            return std::nullopt;
        }
        return values[n - 1];
    };
}

sdk::ExitCode UsageCode(std::string_view line, const ResultLookup& results = {})
{
    try
    {
        (void)Tokenize(line, results);
    }
    catch (const sdk::Error& e)
    {
        return e.Code();
    }
    return sdk::ExitCode::Ok;
}

} // namespace

TEST_CASE("Tokenize splits on blanks")
{
    CHECK(Tokenize("") == Words{});
    CHECK(Tokenize("   \t ") == Words{});
    CHECK(Tokenize("ls") == Words{ "ls" });
    CHECK(Tokenize("  rm  -r\t/old  ") == Words{ "rm", "-r", "/old" });
}

TEST_CASE("Tokenize handles quotes and escapes like a POSIX shell")
{
    CHECK(Tokenize("cat 'my entry'") == Words{ "cat", "my entry" });
    CHECK(Tokenize("cat \"my entry\"") == Words{ "cat", "my entry" });
    CHECK(Tokenize("cat my\\ entry") == Words{ "cat", "my entry" });
    CHECK(Tokenize("set e note 'it\"s'") == Words{ "set", "e", "note", "it\"s" });
    CHECK(Tokenize("set e note \"it's \\\"quoted\\\"\"") == Words{ "set", "e", "note", "it's \"quoted\"" });
    // Words are glued together from their parts.
    CHECK(Tokenize("a'b c'\"d e\"f") == Words{ "ab cd ef" });
    // Inside double quotes, a backslash escapes only " \ and $.
    CHECK(Tokenize("\"a\\b\\\\c\"") == Words{ "a\\b\\c" });
    // Inside single quotes, nothing is special.
    CHECK(Tokenize("'a\\b $1'") == Words{ "a\\b $1" });
}

TEST_CASE("Tokenize keeps empty quoted words")
{
    CHECK(Tokenize("set e note ''") == Words{ "set", "e", "note", "" });
    CHECK(Tokenize("\"\" x") == Words{ "", "x" });
}

TEST_CASE("Tokenize leaves # alone, because field selectors look like #2")
{
    CHECK(Tokenize("cat entry #2") == Words{ "cat", "entry", "#2" });
}

TEST_CASE("$N expands to one word, never split")
{
    const ResultLookup results = Results({ "/work/github", "/home/my mail" });
    CHECK(Tokenize("cat $1", results) == Words{ "cat", "/work/github" });
    CHECK(Tokenize("cat $2", results) == Words{ "cat", "/home/my mail" });
    CHECK(Tokenize("cat \"$2\"", results) == Words{ "cat", "/home/my mail" });
    CHECK(Tokenize("cat x$1y", results) == Words{ "cat", "x/work/githuby" });
    CHECK(Tokenize("mv $1 $2", results) == Words{ "mv", "/work/github", "/home/my mail" });
}

TEST_CASE("$ is literal where it cannot be a result")
{
    const ResultLookup results = Results({ "/a" });
    CHECK(Tokenize("echo '$1'", results) == Words{ "echo", "$1" });
    CHECK(Tokenize("echo \\$1", results) == Words{ "echo", "$1" });
    CHECK(Tokenize("echo \"\\$1\"", results) == Words{ "echo", "$1" });
    CHECK(Tokenize("echo $ $x a$", results) == Words{ "echo", "$", "$x", "a$" });
    // Without a lookup (password-command), $N is literal.
    CHECK(Tokenize("cmd $1") == Words{ "cmd", "$1" });
}

TEST_CASE("Tokenize reports incomplete lines and unknown results as usage errors")
{
    CHECK(UsageCode("cat 'open") == sdk::ExitCode::Usage);
    CHECK(UsageCode("cat \"open") == sdk::ExitCode::Usage);
    CHECK(UsageCode("cat trailing\\") == sdk::ExitCode::Usage);
    CHECK(UsageCode("cat $1", Results({})) == sdk::ExitCode::Usage);
    CHECK(UsageCode("cat $0", Results({ "/a" })) == sdk::ExitCode::Usage);
    CHECK(UsageCode("cat $99999999999999999999999", Results({ "/a" })) == sdk::ExitCode::Usage);
    try
    {
        (void)Tokenize("cat $3", Results({ "/a" }));
        FAIL("expected an error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(std::string(e.what()) == "no result $3");
    }
}

namespace
{

Expansions WithVariables(std::map<std::string, std::string> variables, std::vector<std::string> results = {})
{
    return { Results(std::move(results)), [variables](std::string_view name) -> std::optional<std::string> {
                const auto it = variables.find(std::string(name));
                return it == variables.end() ? std::nullopt : std::optional(it->second);
            } };
}

std::string ErrorOf(std::string_view line, const Expansions& expansions, std::string* hint = nullptr)
{
    try
    {
        (void)Tokenize(line, expansions);
    }
    catch (const sdk::Error& e)
    {
        CHECK(e.Code() == sdk::ExitCode::Usage);
        if (hint)
        {
            *hint = e.Hint();
        }
        return e.what();
    }
    return "no error";
}

} // namespace

TEST_CASE("$NAME and ${NAME} expand to one word, never split")
{
    const Expansions vars = WithVariables({ { "e", "/work/my entry" }, { "user", "tony" }, { "_x9", "1" } }, { "/a" });
    CHECK(Tokenize("cat $e", vars) == Words{ "cat", "/work/my entry" });
    CHECK(Tokenize("cat \"$e\"/x", vars) == Words{ "cat", "/work/my entry/x" });
    CHECK(Tokenize("echo $user-$_x9", vars) == Words{ "echo", "tony-1" });
    CHECK(Tokenize("echo ${user}s ${1}b", vars) == Words{ "echo", "tonys", "/ab" });
    CHECK(Tokenize("echo $user$_x9", vars) == Words{ "echo", "tony1" });
    // A value is not expanded again.
    const Expansions dollar = WithVariables({ { "p", "pa$word $1" } }, { "/a" });
    CHECK(Tokenize("echo $p", dollar) == Words{ "echo", "pa$word $1" });
}

TEST_CASE("$ stays literal where it cannot expand")
{
    const Expansions vars = WithVariables({ { "x", "X" } });
    CHECK(Tokenize("echo '$x' \\$x \"\\$x\"", vars) == Words{ "echo", "$x", "$x", "$x" });
    CHECK(Tokenize("echo $ $- $/ a$", vars) == Words{ "echo", "$", "$-", "$/", "a$" });
    // Without lookups (password-command), nothing expands, not even ${...}.
    CHECK(Tokenize("cmd $x ${x} ${") == Words{ "cmd", "$x", "${x}", "${" });
    // $N alone, as the old overload does.
    CHECK(Tokenize("cmd $x $1", Results({ "/a" })) == Words{ "cmd", "$x", "/a" });
}

TEST_CASE("an unknown variable, or a malformed ${...}, is a usage error with a hint")
{
    const Expansions vars = WithVariables({ { "x", "X" } }, { "/a" });
    std::string hint;
    CHECK(ErrorOf("cat pa$sword", vars, &hint) == "no variable $sword");
    CHECK(hint.find("set it with 'set sword VALUE'") != std::string::npos);
    CHECK(hint.find("\\$") != std::string::npos);
    CHECK(ErrorOf("cat ${nope}", vars) == "no variable $nope");
    CHECK(ErrorOf("cat ${x", vars) == "unterminated ${");
    CHECK(ErrorOf("cat ${}", vars) == "bad substitution ${}");
    CHECK(ErrorOf("cat ${9x}", vars) == "bad substitution ${9x}");
    CHECK(ErrorOf("cat ${2}", vars) == "no result $2");
    CHECK(IsVariableName("a_1"));
    CHECK_FALSE(IsVariableName("1a"));
    CHECK_FALSE(IsVariableName("a-b"));
    CHECK_FALSE(IsVariableName(std::string(65, 'a')));
}

TEST_CASE("TokenizePartial reports words, offsets and an open quote")
{
    PartialLine line = TokenizePartial("");
    CHECK(line.words.empty());
    CHECK(line.atWordStart);

    line = TokenizePartial("cat ");
    REQUIRE(line.words.size() == 1);
    CHECK(line.atWordStart);

    line = TokenizePartial("cat /wo");
    REQUIRE(line.words.size() == 2);
    CHECK_FALSE(line.atWordStart);
    CHECK(line.words[1].text == "/wo");
    CHECK(line.words[1].begin == 4);
    CHECK(line.words[1].end == 7);
    CHECK(line.openQuote == 0);

    line = TokenizePartial("cat 'my en");
    REQUIRE(line.words.size() == 2);
    CHECK(line.words[1].text == "my en");
    CHECK(line.words[1].begin == 4);
    CHECK(line.openQuote == '\'');

    line = TokenizePartial("cat \"a b\" my\\ en");
    REQUIRE(line.words.size() == 3);
    CHECK(line.words[1].text == "a b");
    CHECK(line.openQuote == 0);
    CHECK(line.words[2].text == "my en");

    // Never fails: a trailing backslash and $N are taken as typed.
    line = TokenizePartial("cat $1 x\\");
    REQUIRE(line.words.size() == 3);
    CHECK(line.words[1].text == "$1");
    CHECK(line.words[2].text == "x");
}

TEST_CASE("QuoteWord round-trips through Tokenize")
{
    for (const std::string word : { "plain", "my entry", "it's", "say \"hi\"", "back\\slash", "$1", "tab\there", "" })
    {
        const std::string quoted = QuoteWord(word);
        CHECK(Tokenize(quoted, Results({ "/x" })) == Words{ word });
    }
    CHECK(QuoteWord("plain") == "plain");
    CHECK(QuoteWord("my entry") == "my\\ entry");
}
