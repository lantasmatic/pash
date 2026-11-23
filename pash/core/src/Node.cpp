#include "pash/core/Node.h"

#include "pash/core/Error.h"
#include "pash/core/Names.h"

#include "NodeAccess.h"
#include "Text.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace pash::core
{

namespace
{

using Children = std::vector<std::unique_ptr<Node>>;

/**
 * @brief The sort order of children: groups before entries, then byte-wise by name. std::string compares bytes as
 * unsigned char, so UTF-8 names sort by code point.
 */
bool Before(const Node& node, NodeKind kind, std::string_view name) noexcept
{
    if (node.Kind() != kind)
    {
        return node.IsGroup();
    }
    return std::string_view(node.Name()) < name;
}

Children::const_iterator Lookup(const Children& children, NodeKind kind, std::string_view name) noexcept
{
    const auto position = std::lower_bound(
        children.begin(), children.end(), name,
        [kind](const std::unique_ptr<Node>& node, std::string_view key) { return Before(*node, kind, key); });
    if (position != children.end() && (*position)->Kind() == kind && (*position)->Name() == name)
    {
        return position;
    }
    return children.end();
}

} // namespace

// ---- Node ----------------------------------------------------------------------------------------------------------

Node::Node(NodeKind kind, std::string name) noexcept : _kind(kind), _name(std::move(name))
{
}

Node::~Node() = default;

VaultPath Node::Path() const
{
    std::vector<std::string> segments;
    for (const Node* node = this; node->_parent; node = node->_parent)
    {
        segments.push_back(node->_name);
    }
    std::reverse(segments.begin(), segments.end());
    return VaultPath::FromSegments(std::move(segments));
}

// ---- Group ---------------------------------------------------------------------------------------------------------

Group::Group(std::string name) noexcept : Node(NodeKind::Group, std::move(name))
{
}

Group::~Group() = default;

const Node* Group::Child(std::string_view name) const noexcept
{
    return detail::NodeAccess::FindChild(*this, name);
}

// ---- Entry ---------------------------------------------------------------------------------------------------------

Entry::Entry(std::string name) noexcept : Node(NodeKind::Entry, std::move(name))
{
}

Entry::~Entry()
{
    for (Field& field : _fields)
    {
        detail::WipeString(field.value);
    }
}

std::optional<std::size_t> Entry::IndexOf(std::string_view selector) const noexcept
{
    if (IsFieldIndexSelector(selector))
    {
        std::size_t position = 0;
        for (const char digit : selector.substr(1))
        {
            if (position > (std::numeric_limits<std::size_t>::max() - 9) / 10)
            {
                return std::nullopt;
            }
            position = position * 10 + static_cast<std::size_t>(digit - '0');
        }
        if (position == 0 || position > _fields.size())
        {
            return std::nullopt;
        }
        return position - 1;
    }

    const auto field =
        std::find_if(_fields.begin(), _fields.end(), [selector](const Field& f) { return f.name == selector; });
    if (field == _fields.end())
    {
        return std::nullopt;
    }
    return static_cast<std::size_t>(field - _fields.begin());
}

const Field* Entry::FindField(std::string_view selector) const noexcept
{
    const auto index = IndexOf(selector);
    return index ? &_fields[*index] : nullptr;
}

const Field& Entry::GetField(std::string_view selector) const
{
    const Field* field = FindField(selector);
    if (!field)
    {
        throw NotFound("no field " + detail::Quote(selector) + " in " + detail::Quote(Path()));
    }
    return *field;
}

// ---- NodeAccess ----------------------------------------------------------------------------------------------------

namespace detail
{

std::unique_ptr<Group> NodeAccess::NewGroup(std::string name)
{
    return std::unique_ptr<Group>(new Group(std::move(name)));
}

std::unique_ptr<Entry> NodeAccess::NewEntry(std::string name)
{
    return std::unique_ptr<Entry>(new Entry(std::move(name)));
}

Node* NodeAccess::FindChild(const Group& group, std::string_view name) noexcept
{
    const Children& children = group._children;
    for (const NodeKind kind : { NodeKind::Group, NodeKind::Entry })
    {
        const auto position = Lookup(children, kind, name);
        if (position != children.end())
        {
            return position->get();
        }
    }
    return nullptr;
}

void NodeAccess::InsertChild(Group& group, std::unique_ptr<Node> child)
{
    Children& children = group._children;
    const NodeKind kind = child->Kind();
    const std::string_view name = child->Name();
    const auto position = std::lower_bound(
        children.begin(), children.end(), name,
        [kind](const std::unique_ptr<Node>& node, std::string_view key) { return Before(*node, kind, key); });
    Node* adopted = child.get();
    children.insert(position, std::move(child));
    adopted->_parent = &group;
}

std::unique_ptr<Node> NodeAccess::TakeChild(Group& group, const Node& child) noexcept
{
    Children& children = group._children;
    const auto position = std::find_if(children.begin(), children.end(),
                                       [&child](const std::unique_ptr<Node>& node) { return node.get() == &child; });
    std::unique_ptr<Node> taken = std::move(*position);
    children.erase(position);
    taken->_parent = nullptr;
    return taken;
}

void NodeAccess::ReserveChildren(Group& group, std::size_t extra)
{
    group._children.reserve(group._children.size() + extra);
}

void NodeAccess::RenameChild(Group& group, const Node& child, std::string name) noexcept
{
    std::unique_ptr<Node> taken = TakeChild(group, child);
    taken->_name = std::move(name);
    // The vector just shrank by one, so inserting cannot reallocate and cannot throw.
    InsertChild(group, std::move(taken));
}

void NodeAccess::AppendField(Entry& entry, Field&& field)
{
    std::vector<Field>& fields = entry._fields;
    if (fields.size() == fields.capacity())
    {
        // Grow by hand, so the strings left behind in the old storage can be wiped.
        std::vector<Field> grown;
        grown.reserve(std::max<std::size_t>(4, fields.capacity() * 2));
        for (Field& old : fields)
        {
            grown.push_back(std::move(old));
        }
        for (Field& old : fields)
        {
            WipeString(old.value);
        }
        fields.swap(grown);
    }
    fields.push_back(std::move(field));
}

void NodeAccess::EraseField(Entry& entry, std::size_t index) noexcept
{
    std::vector<Field>& fields = entry._fields;
    // Swap rather than shift, so no moved-from copy of a value is left behind in the vector.
    for (std::size_t i = index; i + 1 < fields.size(); ++i)
    {
        std::swap(fields[i], fields[i + 1]);
    }
    WipeString(fields.back().value);
    fields.pop_back();
}

std::unique_ptr<Node> NodeAccess::Clone(const Node& node)
{
    if (const Group* group = node.AsGroup())
    {
        std::unique_ptr<Group> copy = NewGroup(group->Name());
        CloneChildren(*group, *copy);
        return copy;
    }
    const Entry& entry = *node.AsEntry();
    std::unique_ptr<Entry> copy = NewEntry(entry.Name());
    copy->_fields = entry._fields;
    return copy;
}

void NodeAccess::CloneChildren(const Group& from, Group& to)
{
    to._children.reserve(from._children.size());
    for (const std::unique_ptr<Node>& child : from._children)
    {
        std::unique_ptr<Node> copy = Clone(*child);
        copy->_parent = &to;
        to._children.push_back(std::move(copy));
    }
}

std::size_t NodeAccess::Height(const Node& node) noexcept
{
    std::size_t below = 0;
    if (const Group* group = node.AsGroup())
    {
        for (const std::unique_ptr<Node>& child : group->_children)
        {
            below = std::max(below, Height(*child));
        }
    }
    return below + 1;
}

void NodeAccess::Adopt(Group& group) noexcept
{
    for (const std::unique_ptr<Node>& child : group._children)
    {
        child->_parent = &group;
    }
}

} // namespace detail

} // namespace pash::core
