/**
 * @file Node.h
 * @brief Read-only views of the vault tree: groups, entries and fields (ARCHITECTURE.md §6.1).
 * @details Nodes are owned by a Vault and changed only through it, so these classes have no public mutators. A plugin
 * holding `const Vault&` can look at everything and change nothing.
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/VaultPath.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pash::core
{

class Group;
class Entry;
class Vault;

namespace detail
{
struct NodeAccess;
}

/// @brief Discriminator for Node::AsGroup() and Node::AsEntry() across shared library boundaries.
enum class NodeKind : std::uint8_t
{
    Group,
    Entry,
};

/**
 * @brief One named value of an entry, such as "username" or "password".
 * @ingroup core_api
 */
struct Field
{
    std::string name;       ///< Display name and selector within this entry.
    std::string value;      ///< Plaintext even when sensitive. Apply masking before displaying it.
    bool sensitive = false; ///< masked by `cat` unless asked; guessed only when the field is created

    friend bool operator==(const Field&, const Field&) = default;
};

/**
 * @brief A group or an entry.
 * @details Use Kind(), AsGroup() or AsEntry() rather than dynamic_cast, which is unreliable across shared libraries
 * (ARCHITECTURE.md §9.4).
 * @ingroup core_api
 */
class PASH_CORE_API Node
{
public:
    virtual ~Node();

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    /// @brief The node type, fixed at creation.
    NodeKind Kind() const noexcept
    {
        return _kind;
    }

    /// @brief True when AsGroup() returns a non-null pointer.
    bool IsGroup() const noexcept
    {
        return _kind == NodeKind::Group;
    }

    /// @brief True when AsEntry() returns a non-null pointer.
    bool IsEntry() const noexcept
    {
        return _kind == NodeKind::Entry;
    }

    /**
     * @brief The node's name; "" for the root.
     */
    const std::string& Name() const noexcept
    {
        return _name;
    }

    /**
     * @brief The group that contains this node, or nullptr for the root.
     */
    const Group* Parent() const noexcept
    {
        return _parent;
    }

    /**
     * @brief The absolute path of this node.
     */
    VaultPath Path() const;

    /**
     * @brief This node as a group, or nullptr if it is an entry.
     */
    const Group* AsGroup() const noexcept;

    /**
     * @brief This node as an entry, or nullptr if it is a group.
     */
    const Entry* AsEntry() const noexcept;

protected:
    Node(NodeKind kind, std::string name) noexcept;

private:
    friend struct detail::NodeAccess;

    NodeKind _kind;
    std::string _name;
    Group* _parent = nullptr;
};

/**
 * @brief Iterates over a group's children as `const Node&`.
 */
class NodeIterator
{
public:
    using iterator_concept = std::forward_iterator_tag;
    using iterator_category = std::forward_iterator_tag;
    using value_type = Node;
    using difference_type = std::ptrdiff_t;
    using pointer = const Node*;
    using reference = const Node&;

    NodeIterator() noexcept = default;

    explicit NodeIterator(const std::unique_ptr<Node>* position) noexcept : _position(position)
    {
    }

    reference operator*() const noexcept
    {
        return **_position;
    }

    pointer operator->() const noexcept
    {
        return _position->get();
    }

    NodeIterator& operator++() noexcept
    {
        ++_position;
        return *this;
    }

    NodeIterator operator++(int) noexcept
    {
        NodeIterator old = *this;
        ++_position;
        return old;
    }

    friend bool operator==(const NodeIterator&, const NodeIterator&) = default;

private:
    const std::unique_ptr<Node>* _position = nullptr;
};

/**
 * @brief A group's children: groups first, then entries, each in byte-wise name order.
 * @details Invalidated by any insertion, removal or rename in that group.
 */
class NodeRange
{
public:
    explicit NodeRange(std::span<const std::unique_ptr<Node>> children) noexcept : _children(children)
    {
    }

    NodeIterator begin() const noexcept
    {
        return NodeIterator(_children.data());
    }

    NodeIterator end() const noexcept
    {
        return NodeIterator(_children.data() + _children.size());
    }

    std::size_t size() const noexcept
    {
        return _children.size();
    }

    bool empty() const noexcept
    {
        return _children.empty();
    }

    const Node& operator[](std::size_t index) const noexcept
    {
        return *_children[index];
    }

private:
    std::span<const std::unique_ptr<Node>> _children;
};

/**
 * @brief A folder of groups and entries. The root is a group with the empty name.
 * @ingroup core_api
 */
class PASH_CORE_API Group final : public Node
{
public:
    ~Group() override;

    /**
     * @brief The children: groups first, then entries, each in byte-wise name order.
     */
    NodeRange Children() const noexcept
    {
        return NodeRange(_children);
    }

    std::size_t ChildCount() const noexcept
    {
        return _children.size();
    }

    bool Empty() const noexcept
    {
        return _children.empty();
    }

    /**
     * @brief The child of that name, or nullptr. Names are unique among siblings, whatever their kind.
     */
    const Node* Child(std::string_view name) const noexcept;

private:
    friend struct detail::NodeAccess;
    friend class Vault;

    explicit Group(std::string name) noexcept;

    std::vector<std::unique_ptr<Node>> _children; // sorted: groups first, then entries, each by name
};

/**
 * @brief A password item: an ordered list of fields with unique names, and an optional note. PassBashPro called it an
 * Item.
 * @ingroup core_api
 */
class PASH_CORE_API Entry final : public Node
{
public:
    /**
     * @brief Wipes the field values and the note on a best-effort basis.
     */
    ~Entry() override;

    /**
     * @brief The fields in their meaningful order. Invalidated by any change to this entry's fields.
     */
    std::span<const Field> Fields() const noexcept
    {
        return _fields;
    }

    std::size_t FieldCount() const noexcept
    {
        return _fields.size();
    }

    /**
     * @brief The 0-based index of a field.
     * @param selector A field name, or a number for the field at that position, counting from 0 as users see it.
     * @return The index, or nothing if there is no such field.
     */
    std::optional<std::size_t> IndexOf(std::string_view selector) const noexcept;

    /**
     * @brief The field a selector names, or nullptr. See IndexOf() for the selector syntax.
     */
    const Field* FindField(std::string_view selector) const noexcept;

    /**
     * @brief The field a selector names. See IndexOf() for the selector syntax.
     * @throws NotFound If there is no such field.
     */
    const Field& GetField(std::string_view selector) const;

    /**
     * @brief Free text of any number of lines, never masked and never addressed as a field. Empty if there is none.
     */
    const std::string& Note() const noexcept
    {
        return _note;
    }

private:
    friend struct detail::NodeAccess;

    explicit Entry(std::string name) noexcept;

    std::vector<Field> _fields;
    std::string _note;
};

inline const Group* Node::AsGroup() const noexcept
{
    return IsGroup() ? static_cast<const Group*>(this) : nullptr;
}

inline const Entry* Node::AsEntry() const noexcept
{
    return IsEntry() ? static_cast<const Entry*>(this) : nullptr;
}

} // namespace pash::core
