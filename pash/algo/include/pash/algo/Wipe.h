/**
 * @file Wipe.h
 * @brief Erasing secrets from memory.
 */

#pragma once

#include <cstddef>
#include <span>

namespace pash::algo
{

/**
 * @brief Overwrite a memory region with zeros in a way the compiler cannot optimise away.
 * @param data The memory to wipe. May be null if size is 0.
 * @param size The number of bytes to wipe.
 */
void SecureWipe(void* data, std::size_t size) noexcept;

/**
 * @brief Overwrite a byte buffer with zeros.
 * @param data The bytes to wipe.
 */
inline void SecureWipe(std::span<std::byte> data) noexcept
{
    SecureWipe(data.data(), data.size());
}

} // namespace pash::algo
