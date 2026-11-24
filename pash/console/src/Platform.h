/**
 * @file Platform.h
 * @brief Private operating system helpers of the console library. Implemented in posix/ and windows/.
 */

#pragma once

#include <ctime>
#include <optional>
#include <string>

namespace pash::console::detail
{

/**
 * @brief Read an environment variable.
 */
std::optional<std::string> GetEnvironment(const char* name);

/**
 * @brief Whether the terminal can show non-ASCII glyphs (box drawing, braille spinners): a UTF-8 locale on POSIX
 * (LC_ALL, then LC_CTYPE, then LANG); always on Windows, whose console is switched to UTF-8 at startup.
 */
bool UnicodeOutput();

/**
 * @brief Local time, thread-safe.
 */
std::tm LocalTime(std::time_t time) noexcept;

} // namespace pash::console::detail
