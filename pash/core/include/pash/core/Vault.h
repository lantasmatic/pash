/**
 * @file Vault.h
 * @brief The decrypted vault: one tree, viewed through const references and changed only through its methods.
 */

#pragma once

/**
 * @defgroup core_api Vault model and storage
 * @brief Use VaultPath and Vault for edits. The shell coordinates Transaction, FileLock and VaultStore.
 * @see pash::core
 */

#include "pash/core/Export.h"
#include "pash/core/Node.h"
#include "pash/core/VaultPath.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace pash::core
{

namespace detail
{
struct NodeAccess;
}

/**
 * @brief What Vault::Walk() does after visiting a node.
 */
enum class WalkAction : std::uint8_t
{
    Continue,     ///< go on, into the node's children
    SkipChildren, ///< go on, but not into this node's children
    Stop,         ///< end the walk
};

/**
 * @brief The tree of groups, entries and fields: the single place where vault data is viewed and changed.
 * @details
 * - **Viewing:** everything is reachable through const references (Root(), Get…(), Walk()). Commands with `Read`
 *   access get a `const Vault&`.
 * - **Editing:** every change is a method here, addressed by a VaultPath plus, for fields, a selector (a field name or
 *   its position, see Entry::IndexOf()). Each one validates first and changes nothing when it throws, except that an
 * allocation failure in Merge() can leave it partly done; the shell's Transaction covers that. Every real change raises
 *   Revision(); setting what is already there changes nothing.
 * - **References:** a `const Node&` stays valid until that node or one of its ancestors is removed, or the vault is
 *   assigned to or destroyed. A group's Children() range is invalidated by any insertion, removal or rename in that
 *   group. Field pointers and spans are invalidated by any change to that entry's fields. Never change the vault while
 *   iterating over it.
 * - **Secrets:** field values and notes are wiped on a best-effort basis when they are overwritten or removed and when
 *   entries are destroyed. Copies a caller made are out of reach.
 * - Nothing here is thread-safe.
 * @ingroup core_api
 */
class PASH_CORE_API Vault
{
public:
    /**
     * @brief Called for each node by Walk(), with its depth below the starting node (0 for the start). It must not
     * change the vault.
     */
    using Visitor = std::function<WalkAction(const Node& node, std::size_t depth)>;

    /**
     * @brief An empty vault: just the root group.
     */
    Vault();

    /**
     * @brief A deep copy, with the same revision. Used for transaction snapshots; vaults are small.
     */
    Vault(const Vault& other);

    /**
     * @brief Takes the tree; other is left empty but valid.
     */
    Vault(Vault&& other) noexcept;

    /**
     * @brief Replaces the tree with a deep copy of other's. Counts as one change.
     */
    Vault& operator=(const Vault& other);

    /**
     * @brief Replaces the tree with other's; other is left empty but valid. Counts as one change.
     */
    Vault& operator=(Vault&& other) noexcept;

    ~Vault();

    // ---- viewing ---------------------------------------------------------------------------------------------------

    /// @brief Borrow the always-present root group. Its absolute path is `/`.
    const Group& Root() const noexcept
    {
        return _root;
    }

    /**
     * @brief The node at a path, or nullptr if there is none.
     */
    const Node* Find(const VaultPath& path) const noexcept;

    /**
     * @brief Borrow a node of either kind. For an optional lookup use Find().
     * @throws NotFound If there is no node at the path. NotAGroup If the path goes through an entry.
     */
    const Node& Get(const VaultPath& path) const;

    /**
     * @brief Borrow a group for traversal. Use Group::Children() before making changes.
     * @throws NotFound, NotAGroup
     */
    const Group& GetGroup(const VaultPath& path) const;

    /**
     * @brief Borrow an entry by absolute vault path. A group cannot be used as an entry.
     * @throws NotFound, NotAGroup, NotAnEntry
     */
    const Entry& GetEntry(const VaultPath& path) const;

    /**
     * @brief Resolve a field without copying its value.
     * @param entry Path to the containing entry.
     * @param selector Field name or zero-based decimal position.
     * @return A borrowed field. Look it up again after changing the entry's fields.
     * @throws NotFound If the entry or the field does not exist. NotAGroup, NotAnEntry
     */
    const Field& GetField(const VaultPath& entry, std::string_view selector) const;

    /**
     * @brief Visit the node at from and everything below it, depth first, parents before children, in Children()
     * order.
     * @throws NotFound, NotAGroup If from does not exist. Whatever visit throws.
     */
    void Walk(const VaultPath& from, const Visitor& visit) const;

    // ---- editing groups and entries ------------------------------------------------------------------------------

    /**
     * @brief Create a group.
     * @param path Where to create the group.
     * @param parents Also create missing ancestor groups (like `mkdir -p`).
     * @throws AlreadyExists If anything exists at the path. NotFound If the parent is missing and parents is false.
     * NotAGroup If an ancestor is an entry. InvalidOperation If the path is deeper than kMaxDepth.
     */
    void CreateGroup(const VaultPath& path, bool parents = true);

    /**
     * @brief Create an empty entry. Entries live only inside groups.
     * @param path Where to create the entry.
     * @param parents Also create missing ancestor groups.
     * @throws Like CreateGroup().
     */
    void CreateEntry(const VaultPath& path, bool parents = true);

    /**
     * @brief Remove a group or an entry.
     * @param path The group or entry to remove.
     * @param recursive Allow removing a non-empty group and everything in it.
     * @throws NotFound, NotAGroup. NotEmpty If a non-empty group is removed without recursive. InvalidOperation For the
     * root.
     */
    void Remove(const VaultPath& path, bool recursive = false);

    /**
     * @brief Move a group or an entry into another group, keeping its name.
     * @return The new path. Moving a node into the group it is already in changes nothing.
     * @throws NotFound, NotAGroup. AlreadyExists If the target holds that name. InvalidOperation For the root, for a
     * group moved into itself or its own subtree, or if the result would nest deeper than kMaxDepth.
     */
    VaultPath Move(const VaultPath& source, const VaultPath& targetGroup);

    /**
     * @brief Move a group or an entry to a new path, which may also give it a new name (like `mv a/x b/y`).
     * @return The new path. Moving a node to where it is changes nothing; within its own group this is Rename().
     * @throws NotFound If the source or the target's parent is missing. NotAGroup If the target's parent is an entry.
     * AlreadyExists If something is at the target already. InvalidOperation For the root, for a group moved into its
     * own subtree, or if the result would nest deeper than kMaxDepth.
     */
    VaultPath MoveTo(const VaultPath& source, const VaultPath& target);

    /**
     * @brief Rename a group or an entry in place. Renaming to the current name changes nothing.
     * @throws NotFound, NotAGroup, InvalidName. AlreadyExists If a sibling has that name. InvalidOperation For the
     * root.
     */
    void Rename(const VaultPath& path, std::string_view newName);

    // ---- editing fields
    // ----------------------------------------------------------------------------------------------

    /**
     * @brief Set a field's value, creating the field at the end if a name is given and there is no such field.
     * @param entry The entry whose field is set.
     * @param selector A field name, or the position of an existing field.
     * @param value The new value. Wiped after use whatever happens.
     * @param sensitive For a new field, nothing means GuessSensitive(); for an existing field, nothing keeps its flag.
     * @throws NotFound If the entry is missing, or a position names no field. NotAGroup, NotAnEntry. InvalidName For a
     * bad new field name. InvalidValue For a bad value.
     */
    void SetField(const VaultPath& entry, std::string_view selector, std::string value,
                  std::optional<bool> sensitive = std::nullopt);

    /**
     * @throws NotFound, NotAGroup, NotAnEntry
     */
    void RemoveField(const VaultPath& entry, std::string_view selector);

    /**
     * @brief Rename a field, keeping its position and value.
     * @throws NotFound, NotAGroup, NotAnEntry, InvalidName. AlreadyExists If another field has that name.
     */
    void RenameField(const VaultPath& entry, std::string_view selector, std::string_view newName);

    /**
     * @brief Move a field to a 0-based position; the fields in between shift.
     * @throws NotFound, NotAGroup, NotAnEntry. InvalidValue If index is not below FieldCount().
     */
    void MoveField(const VaultPath& entry, std::string_view selector, std::size_t index);

    /**
     * @brief Mark a field sensitive (masked by default) or not.
     * @throws NotFound, NotAGroup, NotAnEntry
     */
    void SetSensitive(const VaultPath& entry, std::string_view selector, bool sensitive);

    /**
     * @brief Replace all of an entry's fields at once, in the given order: what the `edit` form saves.
     * @param entry The entry whose fields are replaced.
     * @param fields The new fields. Their values are wiped after use whatever happens.
     * @details Everything is checked first: the names (valid and unique) and the values. Giving the fields the entry
     * already has changes nothing.
     * @throws NotFound, NotAGroup, NotAnEntry, InvalidName, InvalidValue. AlreadyExists If two fields share a name.
     */
    void ReplaceFields(const VaultPath& entry, std::vector<Field> fields);

    /**
     * @brief Set an entry's note; an empty one removes it.
     * @param entry The entry whose note is set.
     * @param note The new note, under the rules of a field value. Wiped after use whatever happens.
     * @throws NotFound, NotAGroup, NotAnEntry, InvalidValue
     */
    void SetNote(const VaultPath& entry, std::string note);

    // ---- bulk ------------------------------------------------------------------------------------------------------

    /**
     * @brief Copy everything under source's root into the group at into, for `import` and `import-legacy`.
     * @details Groups of the same name are merged recursively. Everything is checked before anything changes. Merging
     * a vault into itself works on a copy.
     * @throws NotFound, NotAGroup If into is not a group. AlreadyExists If an entry, or a group and an entry, clash.
     * InvalidOperation If the result would nest deeper than kMaxDepth.
     */
    void Merge(const Vault& source, const VaultPath& into);

    /**
     * @brief A counter raised by every real change. Compare two readings to see whether anything changed.
     */
    std::uint64_t Revision() const noexcept
    {
        return _revision;
    }

private:
    friend struct detail::NodeAccess;

    Group _root;
    std::uint64_t _revision = 0;
};

} // namespace pash::core
