#include <pash/algo/Password.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace pash;

namespace
{

bool Any(std::string_view text, std::string_view set)
{
    return text.find_first_of(set) != std::string_view::npos;
}

} // namespace

TEST_CASE("a generated password has its length and one character of every kind")
{
    const algo::PasswordPolicy policy;
    for (int i = 0; i < 50; ++i)
    {
        const algo::SecureString password = algo::GeneratePassword(policy);
        const std::string_view text = password.View();
        REQUIRE(text.size() == 20);
        CHECK(Any(text, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"));
        CHECK(Any(text, "abcdefghijklmnopqrstuvwxyz"));
        CHECK(Any(text, "0123456789"));
        CHECK(Any(text, algo::kPasswordSymbols));
        CHECK_FALSE(Any(text, " '\"\\`"));
    }
}

TEST_CASE("a policy chooses the kinds of characters, and may leave out those that look alike")
{
    algo::PasswordPolicy policy;
    policy.upper = false;
    policy.symbols = false;
    policy.ambiguous = false;
    CHECK(algo::PasswordClasses(policy) ==
          std::vector<std::string>{ "abcdefghijkmnpqrstuvwxyz", "23456789" }); // no l, o, 0 or 1
    policy.length = 500;
    const algo::SecureString password = algo::GeneratePassword(policy);
    CHECK(std::all_of(password.View().begin(), password.View().end(),
                      [](char c) { return (c >= 'a' && c <= 'z') || (c >= '2' && c <= '9'); }));
    CHECK_FALSE(Any(password.View(), algo::kAmbiguousCharacters));
}

TEST_CASE("passwords differ, and every character is drawn")
{
    algo::PasswordPolicy policy;
    policy.upper = false;
    policy.lower = false;
    policy.symbols = false;
    policy.length = 2000;
    const algo::SecureString digits = algo::GeneratePassword(policy);
    CHECK(std::set<char>(digits.View().begin(), digits.View().end()).size() == 10);

    std::set<std::string> seen;
    for (int i = 0; i < 20; ++i)
    {
        seen.emplace(algo::GeneratePassword({}).View());
    }
    CHECK(seen.size() == 20);
}

TEST_CASE("a policy that cannot be met is refused")
{
    algo::PasswordPolicy none;
    none.upper = none.lower = none.digits = none.symbols = false;
    CHECK(algo::PasswordClasses(none).empty());
    CHECK_THROWS_AS(algo::GeneratePassword(none), std::invalid_argument);

    algo::PasswordPolicy tooShort;
    tooShort.length = 3;
    CHECK_THROWS_AS(algo::GeneratePassword(tooShort), std::invalid_argument);
    tooShort.length = 4;
    CHECK(algo::GeneratePassword(tooShort).Size() == 4);
}
