/**
 * @file WindowsText.h
 * @brief UTF-8 and UTF-16 conversions for the Windows platform files. Empty on other platforms.
 */

#pragma once

#ifdef PASH_PLATFORM_WINDOWS

#include <stdexcept>
#include <string>
#include <string_view>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pash::shell::platform::detail
{

/**
 * @throws std::invalid_argument If the text is not valid UTF-8.
 */
inline std::wstring Widen(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0)
    {
        throw std::invalid_argument("text is not valid UTF-8");
    }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

/**
 * @brief Unpaired surrogates become U+FFFD.
 */
inline std::string Narrow(std::wstring_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0)
    {
        return {};
    }
    std::string narrow(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(), length, nullptr,
                        nullptr);
    return narrow;
}

} // namespace pash::shell::platform::detail

#endif // defined(PASH_PLATFORM_WINDOWS)
