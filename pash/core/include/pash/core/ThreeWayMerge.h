/**
 * @file ThreeWayMerge.h
 * @brief Merging two versions of a vault that both changed since a common one, entry by entry: what `git merge` does
 * with the vaults of two devices (ARCHITECTURE.md §12.2).
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/Node.h"
#include "pash/core/Vault.h"
#include "pash/core/VaultPath.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pash::core
{

/**
 * @brief Settings of ThreeWayMerge().
 */
struct MergeOptions
{
    /// The other side's version of something both sides changed goes beside ours as "<name> (<label>)", then
    /// "<name> (<label> 2)", and so on. Part of a name, so no '/' in it.
    std::string copyLabel = "remote";
};

/**
 * @brief What happened at one path.
 */
enum class MergeEvent : std::uint8_t
{
    Taken,    ///< Changed only on their side (added, changed or removed), so taken.
    Conflict, ///< Changed on both sides, differently: ours stays, and theirs is kept as a copy beside it.
    Restored, ///< Removed here but changed there: theirs is back.
    Kept,     ///< Removed there but changed here (for a group: still holding entries here): ours stays.
};

/**
 * @brief One thing the merge did, or decided.
 */
struct MergeNote
{
    MergeEvent event = MergeEvent::Taken;
    NodeKind kind = NodeKind::Entry; ///< What the path names: in the result, or before a removal.
    VaultPath path;
    std::optional<VaultPath> copy; ///< For a conflict: where their version is.
};

/**
 * @brief What a merge did, in path order.
 */
struct MergeReport
{
    std::vector<MergeNote> notes;
    std::size_t taken = 0;     ///< notes that are MergeEvent::Taken
    std::size_t conflicts = 0; ///< notes that are MergeEvent::Conflict
};

/**
 * @brief Bring into `ours` what changed from `base` to `theirs`.
 * @details A path is what identifies a group or an entry, and an entry is merged whole: its fields in their order,
 * with their sensitive flags, and its note. So moving or renaming is removing and adding.
 * - Changed on their side only: taken. Changed on ours only, or the same on both: ours stays.
 * - Changed on both sides, differently (a group on one side and an entry on the other too): ours stays, and theirs,
 *   with everything in it, goes beside it as "name (remote)".
 * - Removed on one side and changed on the other: the change wins.
 * - A group removed on their side goes only if nothing is left in it on ours.
 *
 * `ours` changes in place through the Vault's own operations: with nothing to take, Revision() does not change.
 * A copy that is there already, the same, is used again, so merging the same versions twice changes nothing.
 * @throws Whatever the Vault's operations throw, such as InvalidOperation for a path too deep. `ours` may then be
 * partly changed: the caller's Transaction rolls it back.
 */
PASH_CORE_API MergeReport ThreeWayMerge(const Vault& base, const Vault& theirs, Vault& ours,
                                        const MergeOptions& options = {});

} // namespace pash::core
