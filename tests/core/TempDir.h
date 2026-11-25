/**
 * @file TempDir.h
 * @brief A fresh, empty directory for one test, removed with everything in it afterwards.
 */

#pragma once

#include <pash/algo/Random.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace pash::tests
{

class TempDir
{
public:
    TempDir()
    {
        std::array<std::byte, 8> random{};
        algo::RandomBytes(random);
        std::string name = "pash-test-";
        for (const std::byte b : random)
        {
            static constexpr char kHex[] = "0123456789abcdef";
            name += kHex[std::to_integer<std::uint8_t>(b) >> 4];
            name += kHex[std::to_integer<std::uint8_t>(b) & 0x0F];
        }
        _path = std::filesystem::temp_directory_path() / name;
        std::filesystem::create_directory(_path);
    }

    ~TempDir()
    {
        std::error_code ignored;
        std::filesystem::permissions(_path, std::filesystem::perms::owner_all, std::filesystem::perm_options::add,
                                     ignored);
        std::filesystem::remove_all(_path, ignored);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& Path() const noexcept
    {
        return _path;
    }

    std::filesystem::path operator/(std::string_view name) const
    {
        return _path / name;
    }

    /**
     * @brief The names in the directory, sorted.
     */
    std::vector<std::string> List() const
    {
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(_path))
        {
            names.push_back(entry.path().filename().string());
        }
        std::sort(names.begin(), names.end());
        return names;
    }

private:
    std::filesystem::path _path;
};

inline std::span<const std::byte> Bytes(std::string_view text)
{
    return std::as_bytes(std::span(text.data(), text.size()));
}

inline std::string Text(std::span<const std::byte> bytes)
{
    return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
}

/**
 * @brief Write a file byte for byte: a text-mode stream would turn "\n" into "\r\n" on Windows.
 */
inline void WriteFile(const std::filesystem::path& file, std::string_view text)
{
    std::ofstream(file, std::ios::binary) << text;
}

/**
 * @brief The bytes of a file, without line-ending translation.
 */
inline std::string ReadFile(const std::filesystem::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

} // namespace pash::tests
