/**
 * @file Names.h
 * @brief The rules for node names, field names and field values.
 * @details One principle drives every rule: a vault the model accepts must encode and decode losslessly, so it can
 * always be saved and opened again. Text is UTF-8. A "control character" is U+0000 to U+001F or U+007F to U+009F.
 */

#pragma once

#include "pash/core/Export.h"

#include <cstddef>
#include <optional>
#include <string_view>

namespace pash::core
{

/**
 * @brief The most segments a node's path may have: groups nest at most this deep, counting the entry itself.
 */
inline constexpr std::size_t kMaxDepth = 64;

/**
 * @brief Whether the text is well-formed UTF-8: no overlong forms, surrogates, code points above U+10FFFF or truncated
 * sequences.
 */
PASH_CORE_API bool IsValidUtf8(std::string_view text) noexcept;

/**
 * @brief Check a group or entry name: not empty, not "." or "..", no '/', valid UTF-8 and no control characters.
 * @details Comparison is exact (case-sensitive).
 * @throws InvalidName Naming the rule that was broken.
 */
PASH_CORE_API void ValidateNodeName(std::string_view name);

/**
 * @brief Check a field name: not empty, valid UTF-8, no control characters, and not made only of digits, which is how
 * fields are addressed by position.
 * @throws InvalidName Naming the rule that was broken.
 */
PASH_CORE_API void ValidateFieldName(std::string_view name);

/**
 * @brief Check a field value or an entry's note: valid UTF-8, and no control characters except tab, line feed and
 * carriage return.
 * @details Values may be empty. Binary data does not belong in fields; attachments go to `archive`.
 * @throws InvalidValue Naming the rule that was broken, but never quoting the value.
 */
PASH_CORE_API void ValidateFieldValue(std::string_view value);

/**
 * @brief Whether a new field of this name should be masked by default.
 * @details True when the name contains password, passwd, pwd, pin, token, secret or key, ignoring ASCII case. Masking
 * too much is the safe failure, so "shipping" counts. The flag is guessed only when a field is created.
 */
PASH_CORE_API bool GuessSensitive(std::string_view fieldName) noexcept;

/**
 * @brief Whether the text is a positional field selector: one or more ASCII digits, the position counting from 0.
 */
PASH_CORE_API bool IsFieldIndexSelector(std::string_view text) noexcept;

/**
 * @brief The position a selector names, counting from 0.
 * @return Nothing if the text is not made only of digits, or the number does not fit.
 */
PASH_CORE_API std::optional<std::size_t> ParseFieldIndex(std::string_view text) noexcept;

} // namespace pash::core
