#include <pash/algo/SecureString.h>

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <utility>

using pash::algo::SecureString;

TEST_CASE("SecureString holds a copy of its text")
{
    std::string source = "hunter2";
    const SecureString secret(source);
    source[0] = 'X';

    CHECK(secret.View() == "hunter2");
    CHECK(secret.Size() == 7);
    CHECK(secret.Bytes().size() == 7);
    CHECK_FALSE(secret.Empty());
}

TEST_CASE("SecureString keeps its text while it grows")
{
    SecureString secret;
    std::string expected;
    for (int i = 0; i < 10000; ++i)
    {
        const char c = static_cast<char>('a' + i % 26);
        secret.Append(c);
        expected += c;
    }
    CHECK(secret.View() == expected);

    secret.Append(std::string_view("!?"));
    CHECK(secret.View() == expected + "!?");
}

TEST_CASE("SecureString can append a view of itself")
{
    // Long enough that appending forces a reallocation while the view still points at the old storage.
    const std::string text(200, 'p');
    SecureString secret(text);
    secret.Append(secret.View());
    CHECK(secret.View() == text + text);

    SecureString small("ab");
    small.Append(small.View());
    CHECK(small.View() == "abab");
}

TEST_CASE("Truncate shortens, Clear empties")
{
    SecureString secret("correct horse");
    secret.Truncate(7);
    CHECK(secret.View() == "correct");
    secret.Truncate(100);
    CHECK(secret.View() == "correct");

    secret.Append(" battery");
    CHECK(secret.View() == "correct battery");

    secret.Clear();
    CHECK(secret.Empty());
    CHECK(secret.View().empty());
    secret.Append('x');
    CHECK(secret.View() == "x");
}

TEST_CASE("SecureString equality, Clone and moves")
{
    SecureString secret("s3cret");
    CHECK(secret == SecureString("s3cret"));
    CHECK_FALSE(secret == SecureString("s3cre"));
    CHECK_FALSE(secret == SecureString("s3creT"));
    CHECK(SecureString() == SecureString(""));

    SecureString copy = secret.Clone();
    copy.Append('!');
    CHECK(secret.View() == "s3cret");

    SecureString moved(std::move(secret));
    CHECK(secret.Empty()); // NOLINT(bugprone-use-after-move): the moved-from state is what is tested
    CHECK(moved.View() == "s3cret");

    copy = std::move(moved);
    CHECK(moved.Empty()); // NOLINT(bugprone-use-after-move)
    CHECK(copy.View() == "s3cret");
}
