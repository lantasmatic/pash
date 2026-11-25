#include "pash/algo/Password.h"

#include "pash/algo/Random.h"
#include "pash/algo/Wipe.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

namespace pash::algo
{

namespace
{

constexpr std::string_view kUpper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view kLower = "abcdefghijklmnopqrstuvwxyz";
constexpr std::string_view kDigits = "0123456789";

} // namespace

std::vector<std::string> PasswordClasses(const PasswordPolicy& policy)
{
    std::vector<std::string> classes;
    const auto add = [&](std::string_view characters, bool wanted) {
        if (!wanted)
        {
            return;
        }
        std::string kept;
        for (const char c : characters)
        {
            if (policy.ambiguous || kAmbiguousCharacters.find(c) == std::string_view::npos)
            {
                kept += c;
            }
        }
        classes.push_back(std::move(kept));
    };
    add(kUpper, policy.upper);
    add(kLower, policy.lower);
    add(kDigits, policy.digits);
    add(kPasswordSymbols, policy.symbols);
    return classes;
}

SecureString GeneratePassword(const PasswordPolicy& policy)
{
    const std::vector<std::string> classes = PasswordClasses(policy);
    if (classes.empty())
    {
        throw std::invalid_argument("a password policy needs at least one kind of character");
    }
    if (policy.length < classes.size())
    {
        throw std::invalid_argument("a password of this length cannot hold one character of each kind");
    }
    std::string alphabet;
    for (const std::string& characters : classes)
    {
        alphabet += characters;
    }
    const std::size_t limit = 256 - 256 % alphabet.size();

    SecureString password;
    std::array<std::byte, 64> random{};
    for (;;)
    {
        password.Clear();
        while (password.Size() < policy.length)
        {
            RandomBytes(random);
            for (const std::byte b : random)
            {
                const auto value = static_cast<std::size_t>(b);
                if (value < limit && password.Size() < policy.length)
                {
                    password.Append(alphabet[value % alphabet.size()]);
                }
            }
        }
        const std::string_view text = password.View();
        const bool complete = std::all_of(classes.begin(), classes.end(), [&](const std::string& characters) {
            return text.find_first_of(characters) != std::string_view::npos;
        });
        if (complete)
        {
            SecureWipe(random);
            return password;
        }
    }
}

} // namespace pash::algo
