/**
 * @file Password.h
 * @brief Random passwords, for `generate` and the `edit` form.
 */

#pragma once

#include "pash/algo/SecureString.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace pash::algo
{

/**
 * @brief What a generated password is made of.
 * @ingroup algo_api
 */
struct PasswordPolicy
{
    std::size_t length = 20; ///< ASCII characters to generate. Allow at least one for each enabled class.
    bool upper = true;       ///< A-Z
    bool lower = true;       ///< a-z
    bool digits = true;      ///< 0-9
    bool symbols = true;     ///< kPasswordSymbols
    bool ambiguous = true; ///< Characters that look alike in some fonts (kAmbiguousCharacters); false leaves them out.
};

/**
 * @brief Printable ASCII punctuation, without the quotes, the backslash and the backquote that trip up shells and
 * configuration files when a password is pasted into one.
 */
inline constexpr std::string_view kPasswordSymbols = "!#$%&()*+,-./:;<=>?@[]^_{|}~";

/**
 * @brief Characters that are easy to mistake for one another, in some fonts.
 */
inline constexpr std::string_view kAmbiguousCharacters = "0Oo1lI|";

/**
 * @brief The kinds of characters a policy draws from, in the order upper, lower, digits, symbols: one string each,
 * without the ambiguous characters if the policy leaves them out.
 */
std::vector<std::string> PasswordClasses(const PasswordPolicy& policy);

/**
 * @ingroup algo_api
 * @brief A password of policy.length characters drawn uniformly from its classes, holding at least one of each.
 * @details Every character is a byte from RandomBytes(), kept only below the largest multiple of the alphabet's size,
 * so there is no modulo bias. A password that misses a class is drawn again as a whole, which keeps the result
 * uniform among those that hold every class.
 * @param policy Character classes, exclusions and requested length.
 * @return A new owning buffer. Use SecureString::View() only while the result is alive.
 * @throws std::invalid_argument If the policy leaves no characters, or its length cannot hold one of each class.
 * @throws std::system_error If the random source fails.
 */
SecureString GeneratePassword(const PasswordPolicy& policy);

} // namespace pash::algo
