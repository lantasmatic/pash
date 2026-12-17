/**
 * @file Text.h
 * @brief Private text helpers: quoting for messages, UTF-8 paths, and wiping strings.
 */

#pragma once

#include "pash/core/VaultPath.h"

#include <pash/algo/Wipe.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace pash::core::detail
{

/**
 * @brief Quote text for an error message: '…', with control characters and bytes that are not UTF-8 shown as \\xNN,
 * so a hostile name cannot drive the terminal.
 */
std::string Quote(std::string_view text);

/**
 * @brief Quote a vault path for an error message.
 */
std::string Quote(const VaultPath& path);

/**
 * @brief A filesystem path as UTF-8, on every platform.
 */
std::string PathText(const std::filesystem::path& path);

/**
 * @brief A filesystem path quoted for an error message.
 */
std::string QuotePath(const std::filesystem::path& path);

/**
 * @brief Whether the text contains a control character (U+0000-U+001F, U+007F-U+009F), optionally allowing tab, line
 * feed and carriage return. The text must already be valid UTF-8.
 */
bool HasControl(std::string_view text, bool allowLineBreaks) noexcept;

/**
 * @brief Overwrite a string's whole buffer, including unused capacity, then empty it. Best effort: copies the string
 * made earlier are out of reach.
 */
inline void WipeString(std::string& text) noexcept
{
    // Growing to the capacity never reallocates, and makes the whole buffer legally addressable.
    text.resize(text.capacity());
    algo::SecureWipe(text.data(), text.size());
    text.clear();
}

/**
 * @brief Wipes a string when it goes out of scope.
 */
class StringWiper
{
public:
    explicit StringWiper(std::string& text) noexcept : _text(text)
    {
    }

    ~StringWiper()
    {
        WipeString(_text);
    }

    StringWiper(const StringWiper&) = delete;
    StringWiper& operator=(const StringWiper&) = delete;

private:
    std::string& _text;
};

} // namespace pash::core::detail
