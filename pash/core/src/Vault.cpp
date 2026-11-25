#include "pash/core/Vault.h"

#include "pash/core/Error.h"
#include "pash/core/Names.h"

#include "NodeAccess.h"
#include "Text.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace pash::core
{

namespace
{

using detail::NodeAccess;
using detail::Quote;

/**
 * @brief Follow a path from the root. Throws when asked to, otherwise returns nullptr.
 */
const Node* Resolve(const Group& root, const VaultPath& path, bool throwing)
{
    const Node* node = &root;
    for (const std::string& segment : path.Segments())
    {
        const Group* group = node->AsGroup();
        if (!group)
        {
            if (throwing)
            {
                throw NotAGroup(Quote(node->Path()) + " is an entry, not a group");
            }
            return nullptr;
        }
        node = group->Child(segment);
        if (!node)
        {
            if (throwing)
            {
                throw NotFound("no such group or entry " + Quote(group->Path().Child(segment)));
            }
            return nullptr;
        }
    }
    return node;
}

void CheckDepth(const VaultPath& path, std::size_t depth)
{
    if (depth > kMaxDepth)
    {
        throw InvalidOperation("cannot nest " + Quote(path) + " that deep: at most " + std::to_string(kMaxDepth) +
                               " levels are allowed");
    }
}

/**
 * @brief Check a merge of from's children into to (whose path is at) before anything changes.
 */
void CheckMerge(const Group& from, const Group& to, const VaultPath& at)
{
    for (const Node& child : from.Children())
    {
        const VaultPath path = at.Child(child.Name());
        const Node* existing = to.Child(child.Name());
        if (!existing)
        {
            CheckDepth(path, at.Depth() + NodeAccess::Height(child));
        }
        else if (child.IsGroup() && existing->IsGroup())
        {
            CheckMerge(*child.AsGroup(), *existing->AsGroup(), path);
        }
        else
        {
            throw AlreadyExists(Quote(path) + " already exists");
        }
    }
}

void ApplyMerge(const Group& from, Group& to)
{
    for (const Node& child : from.Children())
    {
        if (const Node* existing = to.Child(child.Name()))
        {
            ApplyMerge(*child.AsGroup(), NodeAccess::Mutable(*existing->AsGroup()));
        }
        else
        {
            NodeAccess::InsertChild(to, NodeAccess::Clone(child));
        }
    }
}

} // namespace

// ---- construction --------------------------------------------------------------------------------------------------

Vault::Vault() : _root(std::string())
{
}

Vault::Vault(const Vault& other) : _root(std::string()), _revision(other._revision)
{
    NodeAccess::CloneChildren(other._root, _root);
}

Vault::Vault(Vault&& other) noexcept : _root(std::string()), _revision(other._revision)
{
    _root._children = std::move(other._root._children);
    other._root._children.clear();
    NodeAccess::Adopt(_root);
    ++other._revision;
}

Vault& Vault::operator=(const Vault& other)
{
    if (this != &other)
    {
        Vault copy(other);
        *this = std::move(copy);
    }
    return *this;
}

Vault& Vault::operator=(Vault&& other) noexcept
{
    if (this != &other)
    {
        _root._children = std::move(other._root._children); // the old tree is destroyed, and its values wiped
        other._root._children.clear();
        NodeAccess::Adopt(_root);
        ++_revision;
        ++other._revision;
    }
    return *this;
}

Vault::~Vault() = default;

// ---- viewing -------------------------------------------------------------------------------------------------------

const Node* Vault::Find(const VaultPath& path) const noexcept
{
    return Resolve(_root, path, false);
}

const Node& Vault::Get(const VaultPath& path) const
{
    return *Resolve(_root, path, true);
}

const Group& Vault::GetGroup(const VaultPath& path) const
{
    const Node& node = Get(path);
    if (!node.IsGroup())
    {
        throw NotAGroup(Quote(path) + " is an entry, not a group");
    }
    return *node.AsGroup();
}

const Entry& Vault::GetEntry(const VaultPath& path) const
{
    const Node& node = Get(path);
    if (!node.IsEntry())
    {
        throw NotAnEntry(Quote(path) + " is a group, not an entry");
    }
    return *node.AsEntry();
}

const Field& Vault::GetField(const VaultPath& entry, std::string_view selector) const
{
    return GetEntry(entry).GetField(selector);
}

void Vault::Walk(const VaultPath& from, const Visitor& visit) const
{
    std::vector<std::pair<const Node*, std::size_t>> pending{ { &Get(from), 0 } };
    while (!pending.empty())
    {
        const auto [node, depth] = pending.back();
        pending.pop_back();

        const WalkAction action = visit(*node, depth);
        if (action == WalkAction::Stop)
        {
            return;
        }
        if (action == WalkAction::Continue && node->IsGroup())
        {
            const NodeRange children = node->AsGroup()->Children();
            for (std::size_t i = children.size(); i > 0; --i)
            {
                pending.emplace_back(&children[i - 1], depth + 1);
            }
        }
    }
}

// ---- editing groups and entries ----------------------------------------------------------------------------------

namespace
{

void Create(Group& root, const VaultPath& path, bool parents, NodeKind kind)
{
    if (path.IsRoot())
    {
        throw AlreadyExists("the root group already exists");
    }
    CheckDepth(path, path.Depth());

    // Find the deepest existing ancestor.
    const auto segments = path.Segments();
    Group* group = &root;
    std::size_t existing = 0;
    for (; existing < segments.size(); ++existing)
    {
        Node* child = NodeAccess::FindChild(*group, segments[existing]);
        if (!child)
        {
            break;
        }
        if (existing + 1 == segments.size())
        {
            throw AlreadyExists(Quote(path) + " already exists");
        }
        if (!child->IsGroup())
        {
            throw NotAGroup(Quote(child->Path()) + " is an entry, not a group");
        }
        group = &NodeAccess::Mutable(*child->AsGroup());
    }
    if (!parents && existing + 1 < segments.size())
    {
        throw NotFound("no such group " + Quote(group->Path().Child(segments[existing])));
    }

    // Build the missing chain detached, then attach it in one step.
    std::unique_ptr<Node> top;
    Group* bottom = nullptr;
    for (std::size_t i = existing; i < segments.size(); ++i)
    {
        std::unique_ptr<Node> node;
        if (i + 1 < segments.size() || kind == NodeKind::Group)
        {
            node = NodeAccess::NewGroup(segments[i]);
        }
        else
        {
            node = NodeAccess::NewEntry(segments[i]);
        }
        Node* raw = node.get();
        if (bottom)
        {
            NodeAccess::InsertChild(*bottom, std::move(node));
        }
        else
        {
            top = std::move(node);
        }
        bottom = raw->IsGroup() ? &NodeAccess::Mutable(*raw->AsGroup()) : nullptr;
    }
    NodeAccess::InsertChild(*group, std::move(top));
}

} // namespace

void Vault::CreateGroup(const VaultPath& path, bool parents)
{
    Create(_root, path, parents, NodeKind::Group);
    ++_revision;
}

void Vault::CreateEntry(const VaultPath& path, bool parents)
{
    Create(_root, path, parents, NodeKind::Entry);
    ++_revision;
}

void Vault::Remove(const VaultPath& path, bool recursive)
{
    if (path.IsRoot())
    {
        throw InvalidOperation("cannot remove the root group");
    }
    const Node& node = Get(path);
    if (node.IsGroup() && !node.AsGroup()->Empty() && !recursive)
    {
        throw NotEmpty(Quote(path) + " is not empty");
    }
    // Destroying the taken subtree wipes its values.
    NodeAccess::TakeChild(NodeAccess::Mutable(*node.Parent()), node);
    ++_revision;
}

VaultPath Vault::Move(const VaultPath& source, const VaultPath& targetGroup)
{
    if (source.IsRoot())
    {
        throw InvalidOperation("cannot move the root group");
    }
    const Node& node = Get(source);
    const Group& target = GetGroup(targetGroup);
    if (node.Parent() == &target)
    {
        return source;
    }
    if (node.IsGroup() && (targetGroup == source || source.IsAncestorOf(targetGroup)))
    {
        throw InvalidOperation("cannot move " + Quote(source) + " into itself");
    }
    VaultPath result = targetGroup.Child(node.Name());
    if (target.Child(node.Name()))
    {
        throw AlreadyExists(Quote(result) + " already exists");
    }
    CheckDepth(result, targetGroup.Depth() + NodeAccess::Height(node));

    Group& to = NodeAccess::Mutable(target);
    NodeAccess::ReserveChildren(to, 1); // after this, nothing can throw
    NodeAccess::InsertChild(to, NodeAccess::TakeChild(NodeAccess::Mutable(*node.Parent()), node));
    ++_revision;
    return result;
}

VaultPath Vault::MoveTo(const VaultPath& source, const VaultPath& target)
{
    if (source.IsRoot())
    {
        throw InvalidOperation("cannot move the root group");
    }
    if (target.IsRoot())
    {
        throw AlreadyExists("'/' already exists");
    }
    const Node& node = Get(source);
    if (target == source)
    {
        return source;
    }
    const VaultPath targetParent = target.Parent();
    const Group& to = GetGroup(targetParent);
    if (node.IsGroup() && source.IsAncestorOf(target))
    {
        throw InvalidOperation("cannot move " + Quote(source) + " into itself");
    }
    if (to.Child(target.Name()))
    {
        throw AlreadyExists(Quote(target) + " already exists");
    }
    if (node.Parent() == &to)
    {
        Rename(source, target.Name());
        return target;
    }
    CheckDepth(target, targetParent.Depth() + NodeAccess::Height(node));

    std::string name(target.Name());
    Group& into = NodeAccess::Mutable(to);
    NodeAccess::ReserveChildren(into, 1); // after this, nothing can throw
    std::unique_ptr<Node> taken = NodeAccess::TakeChild(NodeAccess::Mutable(*node.Parent()), node);
    NodeAccess::SetName(*taken, std::move(name));
    NodeAccess::InsertChild(into, std::move(taken));
    ++_revision;
    return target;
}

void Vault::Rename(const VaultPath& path, std::string_view newName)
{
    if (path.IsRoot())
    {
        throw InvalidOperation("cannot rename the root group");
    }
    ValidateNodeName(newName);
    const Node& node = Get(path);
    if (node.Name() == newName)
    {
        return;
    }
    const Group& parent = *node.Parent();
    if (parent.Child(newName))
    {
        throw AlreadyExists(Quote(path.Parent().Child(newName)) + " already exists");
    }
    NodeAccess::RenameChild(NodeAccess::Mutable(parent), node, std::string(newName));
    ++_revision;
}

// ---- editing fields ------------------------------------------------------------------------------------------------

namespace
{

std::size_t RequireField(const Entry& entry, std::string_view selector)
{
    const auto index = entry.IndexOf(selector);
    if (!index)
    {
        throw NotFound("no field " + Quote(selector) + " in " + Quote(entry.Path()));
    }
    return *index;
}

} // namespace

void Vault::SetField(const VaultPath& entry, std::string_view selector, std::string value,
                     std::optional<bool> sensitive)
{
    const detail::StringWiper wipeValue(value);
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    ValidateFieldValue(value);

    std::vector<Field>& fields = NodeAccess::Fields(target);
    if (const auto index = target.IndexOf(selector))
    {
        Field& field = fields[*index];
        const bool flag = sensitive.value_or(field.sensitive);
        if (field.value == value && field.sensitive == flag)
        {
            return;
        }
        detail::WipeString(field.value);
        field.value = std::move(value);
        field.sensitive = flag;
    }
    else
    {
        if (IsFieldIndexSelector(selector))
        {
            throw NotFound("no field " + Quote(selector) + " in " + Quote(entry));
        }
        ValidateFieldName(selector);
        Field field{ std::string(selector), std::move(value), sensitive.value_or(GuessSensitive(selector)) };
        const detail::StringWiper wipeField(field.value); // if appending throws; afterwards it holds nothing
        NodeAccess::AppendField(target, std::move(field));
    }
    ++_revision;
}

void Vault::RemoveField(const VaultPath& entry, std::string_view selector)
{
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    NodeAccess::EraseField(target, RequireField(target, selector));
    ++_revision;
}

void Vault::RenameField(const VaultPath& entry, std::string_view selector, std::string_view newName)
{
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    const std::size_t index = RequireField(target, selector);
    ValidateFieldName(newName);
    Field& field = NodeAccess::Fields(target)[index];
    if (field.name == newName)
    {
        return;
    }
    if (target.IndexOf(newName))
    {
        throw AlreadyExists("field " + Quote(newName) + " already exists in " + Quote(entry));
    }
    field.name = std::string(newName);
    ++_revision;
}

void Vault::MoveField(const VaultPath& entry, std::string_view selector, std::size_t index)
{
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    const std::size_t from = RequireField(target, selector);
    std::vector<Field>& fields = NodeAccess::Fields(target);
    if (index >= fields.size())
    {
        throw InvalidValue("position " + std::to_string(index) + " is past the end: " + Quote(entry) + " has " +
                           std::to_string(fields.size()) + (fields.size() == 1 ? " field" : " fields"));
    }
    if (from == index)
    {
        return;
    }
    const auto begin = fields.begin();
    if (from < index)
    {
        std::rotate(begin + static_cast<std::ptrdiff_t>(from), begin + static_cast<std::ptrdiff_t>(from + 1),
                    begin + static_cast<std::ptrdiff_t>(index + 1));
    }
    else
    {
        std::rotate(begin + static_cast<std::ptrdiff_t>(index), begin + static_cast<std::ptrdiff_t>(from),
                    begin + static_cast<std::ptrdiff_t>(from + 1));
    }
    ++_revision;
}

void Vault::SetSensitive(const VaultPath& entry, std::string_view selector, bool sensitive)
{
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    Field& field = NodeAccess::Fields(target)[RequireField(target, selector)];
    if (field.sensitive == sensitive)
    {
        return;
    }
    field.sensitive = sensitive;
    ++_revision;
}

void Vault::ReplaceFields(const VaultPath& entry, std::vector<Field> fields)
{
    struct Wiper
    {
        std::vector<Field>& fields;

        ~Wiper()
        {
            for (Field& field : fields)
            {
                detail::WipeString(field.value);
            }
        }
    } wipe{ fields }; // after the swap below it wipes the old fields

    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        ValidateFieldName(fields[i].name);
        ValidateFieldValue(fields[i].value);
        for (std::size_t j = 0; j < i; ++j)
        {
            if (fields[j].name == fields[i].name)
            {
                throw AlreadyExists("field " + Quote(fields[i].name) + " is given twice");
            }
        }
    }
    std::vector<Field>& current = NodeAccess::Fields(target);
    if (current == fields)
    {
        return;
    }
    current.swap(fields);
    ++_revision;
}

void Vault::SetNote(const VaultPath& entry, std::string note)
{
    const detail::StringWiper wipeNote(note);
    Entry& target = NodeAccess::Mutable(GetEntry(entry));
    ValidateFieldValue(note);
    std::string& current = NodeAccess::Note(target);
    if (current == note)
    {
        return;
    }
    detail::WipeString(current);
    current = std::move(note);
    ++_revision;
}

// ---- bulk ----------------------------------------------------------------------------------------------------------

void Vault::Merge(const Vault& source, const VaultPath& into)
{
    if (&source == this)
    {
        const Vault copy(source);
        Merge(copy, into);
        return;
    }
    const Group& target = GetGroup(into);
    CheckMerge(source._root, target, into);
    if (source._root.Empty())
    {
        return;
    }
    ApplyMerge(source._root, NodeAccess::Mutable(target));
    ++_revision;
}

} // namespace pash::core
