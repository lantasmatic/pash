/**
 * @file Legacy.h
 * @brief Reading the plaintext dump PassBashPro writes with `order 66` (ARCHITECTURE.md §6.8, Appendix A).
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/Vault.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace pash::core::legacy
{

/**
 * @brief A PassBashPro dump mapped to the pash model.
 */
struct LegacyImport
{
    Vault vault;

    /**
     * @brief One line per repair made while mapping, for the user to review: duplicate field keys renamed "key (2)",
     * "key (3)" and so on.
     */
    std::vector<std::string> notes;
};

/**
 * @brief Map a dump: `<Group name>` becomes a group, `<Item name>` an entry, and `<Entry key value weight>` a field.
 * @details Fields are ordered by (weight, key); a missing weight counts as 0. Sensitivity is guessed from the key.
 * Duplicate keys, which PassBashPro's `setk` allowed, are renamed and noted.
 * @throws FormatError Naming the path and line, for malformed XML, unknown elements, an `<Item>` holding a `<Group>`
 * (an old PassBashPro bug: move it out and dump again), a missing name or key, duplicate sibling names, names pash does
 * not accept, or text that is not UTF-8. Dumps written from a non-UTF-8 Windows console code page must be converted to
 * UTF-8 first.
 */
[[nodiscard]] PASH_CORE_API LegacyImport ParsePlainXml(std::string_view xml);

/**
 * @brief Read and map a dump file (at most 64 MiB).
 * @throws NotFound, IoError, FormatError
 */
[[nodiscard]] PASH_CORE_API LegacyImport LoadPlainXml(const std::filesystem::path& file);

} // namespace pash::core::legacy
