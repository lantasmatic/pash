/**
 * @file Hex.h
 * @brief Hex and text helpers for the algo known-answer tests.
 */

#pragma once

#include <cstddef>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace pash::tests
{

inline std::vector<std::byte> FromHex(std::string_view hex)
{
    auto nibble = [](char c) -> unsigned {
        if (c >= '0' && c <= '9')
        {
            return static_cast<unsigned>(c - '0');
        }
        if (c >= 'a' && c <= 'f')
        {
            return static_cast<unsigned>(c - 'a' + 10);
        }
        throw std::invalid_argument("bad hex digit");
    };
    if (hex.size() % 2 != 0)
    {
        throw std::invalid_argument("odd hex length");
    }
    std::vector<std::byte> bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2)
    {
        bytes.push_back(static_cast<std::byte>(nibble(hex[i]) << 4 | nibble(hex[i + 1])));
    }
    return bytes;
}

inline std::string ToHex(std::span<const std::byte> bytes)
{
    constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    for (std::byte b : bytes)
    {
        hex += kDigits[std::to_integer<unsigned>(b) >> 4];
        hex += kDigits[std::to_integer<unsigned>(b) & 0xF];
    }
    return hex;
}

inline std::span<const std::byte> AsBytes(std::string_view text)
{
    return std::as_bytes(std::span(text.data(), text.size()));
}

} // namespace pash::tests
