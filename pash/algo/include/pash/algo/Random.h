/**
 * @file Random.h
 * @brief Cryptographically secure random bytes from the operating system.
 */

#pragma once

#include <cstddef>
#include <span>

namespace pash::algo
{

/**
 * @brief Fill a buffer with cryptographically secure random bytes.
 * @details Uses getrandom(2) on Linux, arc4random_buf(3) on macOS and BCryptGenRandom on Windows. Monocypher has no
 * random number generator of its own, so every salt, nonce and generation id comes from here.
 * @param out The buffer to fill.
 * @throws std::system_error If the operating system's random source fails.
 */
void RandomBytes(std::span<std::byte> out);

} // namespace pash::algo
