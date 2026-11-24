/**
 * @file History.h
 * @brief The line editor's command history.
 */

#pragma once

#include "pash/console/Export.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace pash::console
{

/**
 * @brief Settings of a History.
 */
struct HistoryOptions
{
    std::size_t capacity = 500;   ///< The oldest lines are dropped beyond this.
    bool ignoreSpace = true;      ///< Do not record lines that start with a space (bash's HISTCONTROL=ignorespace).
    bool ignoreDuplicates = true; ///< Do not record a line equal to the previous one.
};

/**
 * @brief Lines entered at the prompt, oldest first.
 * @details Kept in memory only, never written to disk: command lines can hold entry names and values
 * (ARCHITECTURE.md §4.7). Lines are wiped when they are dropped or cleared.
 */
class PASH_CONSOLE_API History
{
public:
    explicit History(HistoryOptions options = {});
    ~History();

    History(const History&) = delete;
    History& operator=(const History&) = delete;

    /**
     * @brief Record a line, unless it is empty or the options exclude it.
     * @return Whether it was recorded.
     */
    bool Add(std::string_view line);

    /**
     * @brief Forget and wipe every line (`history -c`).
     */
    void Clear() noexcept;

    std::size_t Size() const noexcept;

    bool Empty() const noexcept;

    /**
     * @brief A line, 0 being the oldest.
     * @throws std::out_of_range If there is no such line.
     */
    const std::string& At(std::size_t index) const;

    const HistoryOptions& Options() const noexcept;

private:
    HistoryOptions _options;
    std::vector<std::string> _lines;
};

} // namespace pash::console
