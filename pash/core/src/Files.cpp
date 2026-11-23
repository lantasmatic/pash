#include "FilesInternal.h"

#include <pash/algo/Random.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace pash::core::detail
{

std::filesystem::path TemporaryPathFor(const std::filesystem::path& file)
{
    std::array<std::byte, 8> random{};
    algo::RandomBytes(random);

    static constexpr char kHex[] = "0123456789abcdef";
    std::string suffix = ".";
    for (const std::byte b : random)
    {
        const auto value = static_cast<std::uint8_t>(b);
        suffix += kHex[value >> 4];
        suffix += kHex[value & 0x0F];
    }
    suffix += ".tmp";

    std::filesystem::path temporary = file;
    temporary += suffix;
    return temporary;
}

} // namespace pash::core::detail
