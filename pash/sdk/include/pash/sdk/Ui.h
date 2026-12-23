/**
 * @file Ui.h
 * @brief How commands show vault data, so that every command looks the same (ARCHITECTURE.md §4.5, §4.6).
 * @details Names and values come from the vault, so everything here goes through console::EscapeControls(): vault
 * data never drives the terminal. Styles show only where the stream has color.
 */

#pragma once

#include "pash/sdk/Export.h"

#include <pash/console/Style.h>
#include <pash/core/Node.h>
#include <pash/core/VaultPath.h>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace pash::sdk
{

class Context;

namespace ui
{

/**
 * @brief The style of a node's name: console::styles::Group or console::styles::Entry.
 */
PASH_SDK_API console::Style NodeStyle(const core::Node& node) noexcept;

/**
 * @brief A node's name, with a '/' after a group. The root is "/".
 */
PASH_SDK_API std::string NodeLabel(const core::Node& node);

/**
 * @brief A node's absolute path, with a '/' after a group.
 */
PASH_SDK_API std::string PathLabel(const core::Node& node);

/**
 * @brief Whether results show their `$N`: in the interactive shell, on a terminal. A one-shot run forgets its results
 * when it ends, and a pipe wants plain names.
 */
PASH_SDK_API bool ShowsResultNumbers(Context& ctx);

/**
 * @brief The tag shown before item `index` of a list: "$0" to "$9", or empty past sdk::kResultCount, or where
 * results are not numbered (ShowsResultNumbers()).
 */
PASH_SDK_API std::string ResultTag(Context& ctx, std::size_t index);

/**
 * @brief How wide Out() is: the terminal's width when Out() is the terminal, otherwise 80.
 */
PASH_SDK_API std::size_t OutputWidth(Context& ctx);

/**
 * @brief Settings of PrintResults().
 */
struct ResultOptions
{
    bool onePerLine = false; ///< One per line even on a terminal (`ls -1`).
    bool fullPaths = false;  ///< Absolute paths rather than names (`find`).
};

/**
 * @brief Show nodes, and keep the first ten as the results `$0`..`$9` (Session::SetPathResults()).
 * @details On a terminal they go in columns, unless options.onePerLine, each after its ResultTag(). Elsewhere they go
 * one per line, plain, so that `pash ls | grep` works.
 */
PASH_SDK_API void PrintResults(Context& ctx, std::span<const core::Node* const> nodes,
                               const ResultOptions& options = {});

/**
 * @brief Show values one per line, each after its ResultTag(), and keep the first ten as the results `$0`..`$9`
 * (Session::SetValueResults()), for `generate`. On a terminal they are escaped; a pipe gets them as they are.
 */
PASH_SDK_API void PrintValues(Context& ctx, std::span<const std::string_view> values);

/**
 * @brief Keep the entry note as `$9`, clearing the slot if absent.
 */
PASH_SDK_API void KeepNote(Context& ctx, std::string_view note);

/**
 * @brief Settings of PrintEntry().
 */
struct EntryView
{
    bool show = false;    ///< Show sensitive values rather than masking them (`cat --show`).
    bool results = false; ///< Keep the first nine fields and the note in the interactive shell (`cat.results`).
};

/**
 * @brief Show an entry: its path, then its fields with their names aligned, then its note after a blank line.
 * @details
 * - On a terminal each field starts with its position, which is how commands address it: `cat github 1`. With
 *   `view.results`, the first nine values become `$0`..`$8` and the note becomes `$9`. Stored results show
 *   as "$N". A pipe gets no positions.
 * - Sensitive values are masked (console::Mask()) unless `view.show`. The note is never masked.
 * - A value of several lines continues below itself, indented.
 */
PASH_SDK_API void PrintEntry(Context& ctx, const core::Entry& entry, const EntryView& view = {});

} // namespace ui

} // namespace pash::sdk
