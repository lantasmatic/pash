/**
 * @file VaultPath.h
 * @brief Paths to groups and entries inside a vault (ARCHITECTURE.md §6.2).
 */

#pragma once

#include "pash/core/Export.h"

#include <compare>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pash::core
{

/**
 * @brief An immutable, normalised path: the list of names from the root down. The empty list is the root.
 * @details Every segment is a valid node name (ValidateNodeName), so a VaultPath can always be looked up; whether it
 * names a group, an entry or nothing is the vault's business.
 * @ingroup core_api
 */
class PASH_CORE_API VaultPath
{
public:
    /**
     * @brief The root, "/".
     */
    VaultPath() = default;

    /**
     * @brief Parse a path typed by a user.
     * @details A leading '/' makes it absolute; otherwise it is relative to base. "." is skipped and ".." goes up, but
     * never above the root. Repeated and trailing slashes are ignored, so "/work//github/" is "/work/github".
     * @throws InvalidName If the text is empty or a segment is not a valid name.
     */
    [[nodiscard]] static VaultPath Parse(std::string_view text, const VaultPath& base = {});

    /**
     * @brief A path from already-split segments.
     * @throws InvalidName If a segment is not a valid name.
     */
    [[nodiscard]] static VaultPath FromSegments(std::vector<std::string> segments);

    /// @brief True for the empty sequence of names, displayed as `/`.
    bool IsRoot() const noexcept
    {
        return _segments.empty();
    }

    /**
     * @brief The number of segments: 0 for the root.
     */
    std::size_t Depth() const noexcept
    {
        return _segments.size();
    }

    /// @brief Names in root-to-leaf order. The span borrows storage from this path.
    std::span<const std::string> Segments() const noexcept
    {
        return _segments;
    }

    /**
     * @brief The last segment, or "" for the root.
     */
    std::string_view Name() const noexcept
    {
        return _segments.empty() ? std::string_view() : std::string_view(_segments.back());
    }

    /**
     * @brief The parent path. The root's parent is the root.
     */
    [[nodiscard]] VaultPath Parent() const;

    /**
     * @brief This path with one more segment.
     * @throws InvalidName If name is not a valid name.
     */
    [[nodiscard]] VaultPath Child(std::string_view name) const;

    /**
     * @brief Whether this path is a proper ancestor of other: "/a" is an ancestor of "/a/b", but not of "/a" or "/ab".
     */
    bool IsAncestorOf(const VaultPath& other) const noexcept;

    /**
     * @brief "/" for the root, otherwise "/a/b". Groups are not marked with a trailing slash: the path alone does not
     * know what it names.
     */
    std::string ToString() const;

    friend bool operator==(const VaultPath&, const VaultPath&) = default;
    friend std::strong_ordering operator<=>(const VaultPath&, const VaultPath&) = default;

private:
    std::vector<std::string> _segments;
};

} // namespace pash::core
