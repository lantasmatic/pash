/**
 * @file FilesInternal.h
 * @brief Helpers shared by the platform implementations of Files.h.
 */

#pragma once

#include <filesystem>

namespace pash::core::detail
{

/**
 * @brief A fresh temporary path next to file: "<name>.<16 random hex digits>.tmp".
 */
std::filesystem::path TemporaryPathFor(const std::filesystem::path& file);

} // namespace pash::core::detail
