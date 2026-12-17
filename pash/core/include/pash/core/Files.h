/**
 * @file Files.h
 * @brief Reading whole files and replacing them atomically (ARCHITECTURE.md §6.6).
 */

#pragma once

#include "pash/core/Export.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

namespace pash::core
{

/**
 * @brief Read a whole regular file.
 * @param file The file to read.
 * @details On Windows the file is opened with every sharing flag, so it can still be renamed or replaced while it is
 * read.
 * @param maxSize Files larger than this are refused before anything is read.
 * @throws NotFound If the file does not exist. IoError If it cannot be read, is not a regular file, or is larger than
 * maxSize.
 */
[[nodiscard]] PASH_CORE_API std::vector<std::byte> ReadFile(const std::filesystem::path& file, std::size_t maxSize);

/**
 * @brief Replace a file's contents so that a crash leaves either the old or the new file, never a mix.
 * @details
 * 1. Write a new file named "<name>.<random>.tmp" in the same directory, created exclusively with mode 0600, and
 *    flush it to the disk (F_FULLFSYNC on Apple, FlushFileBuffers on Windows).
 * 2. Rename it over the target: rename(), or MoveFileExW with REPLACE_EXISTING and WRITE_THROUGH, retried for about
 *    two seconds while antivirus, indexers or sync clients briefly hold the target.
 * 3. Flush the directory on POSIX, on a best-effort basis: by then the replacement has happened.
 *
 * The descriptors are close-on-exec. The written file always has mode 0600; this is for secrets.
 * @throws IoError If anything before the rename fails. The temporary file is removed and the target is untouched.
 */
PASH_CORE_API void WriteFileAtomically(const std::filesystem::path& file, std::span<const std::byte> bytes);

} // namespace pash::core
