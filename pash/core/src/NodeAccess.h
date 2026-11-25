/**
 * @file NodeAccess.h
 * @brief Private access to the model's internals, for the code in this library that builds and changes trees.
 */

#pragma once

#include "pash/core/Node.h"
#include "pash/core/Vault.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pash::core::detail
{

struct NodeAccess
{
    // ---- construction and mutable access -----------------------------------------------------------------------

    static std::unique_ptr<Group> NewGroup(std::string name);
    static std::unique_ptr<Entry> NewEntry(std::string name);

    static Node& Mutable(const Node& node) noexcept
    {
        return const_cast<Node&>(node);
    }

    static Group& Mutable(const Group& group) noexcept
    {
        return const_cast<Group&>(group);
    }

    static Entry& Mutable(const Entry& entry) noexcept
    {
        return const_cast<Entry&>(entry);
    }

    static std::vector<Field>& Fields(Entry& entry) noexcept
    {
        return entry._fields;
    }

    static std::string& Note(Entry& entry) noexcept
    {
        return entry._note;
    }

    static Group& Root(Vault& vault) noexcept
    {
        return vault._root;
    }

    static void Touch(Vault& vault) noexcept
    {
        ++vault._revision;
    }

    // ---- children: kept sorted, groups first, then entries, each by byte-wise name --------------------------------

    static Node* FindChild(const Group& group, std::string_view name) noexcept;

    /**
     * @brief Insert in sorted position and adopt. Strong guarantee; never throws if capacity was reserved.
     */
    static void InsertChild(Group& group, std::unique_ptr<Node> child);

    /**
     * @brief Remove a child and return it, orphaned. Keeps the vector's capacity.
     */
    static std::unique_ptr<Node> TakeChild(Group& group, const Node& child) noexcept;

    static void ReserveChildren(Group& group, std::size_t extra);

    /**
     * @brief Give a node a new name and move it to its sorted position. Never throws: the name is moved in and the
     * vector keeps its capacity.
     */
    static void RenameChild(Group& group, const Node& child, std::string name) noexcept;

    /**
     * @brief Name a node no group holds (taken out with TakeChild()), before it goes into its new group.
     */
    static void SetName(Node& orphan, std::string name) noexcept
    {
        orphan._name = std::move(name);
    }

    // ---- fields ------------------------------------------------------------------------------------------------

    /**
     * @brief Append a field. When the vector has to grow, the old storage is wiped.
     */
    static void AppendField(Entry& entry, Field&& field);

    /**
     * @brief Remove a field, wiping its value.
     */
    static void EraseField(Entry& entry, std::size_t index) noexcept;

    // ---- trees -------------------------------------------------------------------------------------------------

    static std::unique_ptr<Node> Clone(const Node& node);

    /**
     * @brief Copy from's children into the empty group to, keeping their order.
     */
    static void CloneChildren(const Group& from, Group& to);

    /**
     * @brief The number of levels in a subtree: 1 for an entry or an empty group.
     */
    static std::size_t Height(const Node& node) noexcept;

    /**
     * @brief Make group the parent of all its children (after the children vector was moved in).
     */
    static void Adopt(Group& group) noexcept;
};

} // namespace pash::core::detail
