#include "pash/core/ThreeWayMerge.h"

#include <algorithm>
#include <map>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace pash::core
{

namespace
{

/// Every group and entry of a vault by path, the root left out. Paths sort parents first.
using Index = std::map<VaultPath, const Node*>;

void Collect(const Group& group, const VaultPath& at, Index& index)
{
    for (const Node& child : group.Children())
    {
        VaultPath path = at.Child(child.Name());
        if (const Group* inner = child.AsGroup())
        {
            Collect(*inner, path, index);
        }
        index.emplace(std::move(path), &child);
    }
}

Index Flatten(const Vault& vault)
{
    Index index;
    Collect(vault.Root(), VaultPath(), index);
    return index;
}

const Node* At(const Index& index, const VaultPath& path)
{
    const auto found = index.find(path);
    return found == index.end() ? nullptr : found->second;
}

bool SameEntry(const Entry& a, const Entry& b)
{
    const std::span<const Field> left = a.Fields();
    const std::span<const Field> right = b.Fields();
    return std::equal(left.begin(), left.end(), right.begin(), right.end()) && a.Note() == b.Note();
}

/**
 * @brief The same thing at one path: nothing on either side, a group on both (what is in it has paths of its own), or
 * entries with the same fields and note.
 */
bool Same(const Node* a, const Node* b)
{
    if (!a || !b)
    {
        return !a && !b;
    }
    if (a->Kind() != b->Kind())
    {
        return false;
    }
    return a->IsGroup() || SameEntry(*a->AsEntry(), *b->AsEntry());
}

/// Whole subtrees alike, to recognise a copy an earlier merge made.
bool SameTree(const Node& a, const Node& b)
{
    if (a.Kind() != b.Kind())
    {
        return false;
    }
    if (a.IsEntry())
    {
        return SameEntry(*a.AsEntry(), *b.AsEntry());
    }
    const Group& left = *a.AsGroup();
    const Group& right = *b.AsGroup();
    if (left.ChildCount() != right.ChildCount())
    {
        return false;
    }
    return std::all_of(left.Children().begin(), left.Children().end(), [&](const Node& child) {
        const Node* other = right.Child(child.Name());
        return other && SameTree(child, *other);
    });
}

class Merger
{
public:
    Merger(const Vault& base, const Vault& theirs, Vault& ours, const MergeOptions& options)
        : _base(Flatten(base)), _theirs(Flatten(theirs)), _before(Flatten(ours)), _ours(ours), _options(options)
    {
    }

    MergeReport Run()
    {
        std::set<VaultPath> paths;
        for (const Index* index : { &_base, &_theirs, &_before })
        {
            for (const auto& [path, node] : *index)
            {
                paths.insert(path);
            }
        }

        // Parents come first, so a group is there before what goes in it. Pointers into `ours` from before stay
        // valid: a path is changed only when it is reached, and a subtree removed whole is skipped.
        for (const VaultPath& path : paths)
        {
            if (!Skipped(path))
            {
                Merge(path, At(_base, path), At(_theirs, path), At(_before, path));
            }
        }

        // Groups removed on their side, the deepest first: what is left in one is ours.
        for (auto it = _removedGroups.rbegin(); it != _removedGroups.rend(); ++it)
        {
            const Node* node = _ours.Find(*it);
            if (!node || !node->IsGroup())
            {
                continue;
            }
            if (node->AsGroup()->Empty())
            {
                _ours.Remove(*it);
                Note(MergeEvent::Taken, NodeKind::Group, *it);
            }
            else
            {
                Note(MergeEvent::Kept, NodeKind::Group, *it);
            }
        }

        std::sort(_report.notes.begin(), _report.notes.end(),
                  [](const MergeNote& a, const MergeNote& b) { return a.path < b.path; });
        return std::move(_report);
    }

private:
    void Merge(const VaultPath& path, const Node* base, const Node* theirs, const Node* ours)
    {
        if (Same(ours, theirs) || Same(theirs, base))
        {
            return; // nothing to take
        }
        if (Same(ours, base))
        {
            Take(path, ours, theirs);
        }
        else if (!ours)
        {
            // Removed here, changed there: the change wins.
            if (Put(path, *theirs))
            {
                Note(MergeEvent::Restored, theirs->Kind(), path);
            }
        }
        else if (!theirs)
        {
            Note(MergeEvent::Kept, ours->Kind(), path); // removed there, changed here
        }
        else
        {
            Conflict(path, *ours, *theirs);
        }
    }

    /// Only their side changed this path.
    void Take(const VaultPath& path, const Node* ours, const Node* theirs)
    {
        if (!theirs)
        {
            if (ours->IsGroup())
            {
                _removedGroups.push_back(path); // once what is in it is merged
                return;
            }
            _ours.Remove(path);
            Note(MergeEvent::Taken, NodeKind::Entry, path);
            return;
        }
        if (!ours)
        {
            if (Put(path, *theirs))
            {
                Note(MergeEvent::Taken, theirs->Kind(), path);
            }
            return;
        }
        if (ours->Kind() == theirs->Kind())
        {
            Fill(path, *theirs->AsEntry()); // groups are the Same(): only entries get here
            Note(MergeEvent::Taken, NodeKind::Entry, path);
            return;
        }
        if (ours->IsEntry())
        {
            // An entry became a group there; what is in it comes after.
            _ours.Remove(path);
            _ours.CreateGroup(path, false);
            Note(MergeEvent::Taken, NodeKind::Group, path);
            return;
        }
        // A group became an entry there. Unless this side changed something in it, the group goes, whole.
        if (ChangedBelow(path))
        {
            Conflict(path, *ours, *theirs);
            return;
        }
        _ours.Remove(path, true);
        Create(path, *theirs);
        _skipped.insert(path);
        Note(MergeEvent::Taken, NodeKind::Entry, path);
    }

    /// Both sides changed this path, differently: ours stays, theirs goes beside it.
    void Conflict(const VaultPath& path, const Node& ours, const Node& theirs)
    {
        const VaultPath copy = CopyBeside(path, theirs);
        Note(MergeEvent::Conflict, ours.Kind(), path, copy);
        if (theirs.IsGroup())
        {
            _skipped.insert(path); // what is in theirs went with the copy; ours is an entry, with nothing in it
        }
    }

    /**
     * @brief Put their node at a path. If this side made an entry of a group above it, that is a conflict there
     * instead: their group goes beside our entry, once.
     * @return Whether it was put there.
     */
    bool Put(const VaultPath& path, const Node& theirs)
    {
        const std::span<const std::string> segments = path.Segments();
        for (std::size_t depth = 1; depth < segments.size(); ++depth)
        {
            const VaultPath above =
                VaultPath::FromSegments(std::vector<std::string>(segments.begin(), segments.begin() + depth));
            const Node* node = _ours.Find(above);
            if (node && node->IsEntry())
            {
                if (const Node* group = At(_theirs, above))
                {
                    Conflict(above, *node, *group);
                }
                return false;
            }
        }
        Create(path, theirs);
        return true;
    }

    /// The node itself: a group, or an entry with its fields and note. Groups above it are created.
    void Create(const VaultPath& path, const Node& node)
    {
        if (node.IsGroup())
        {
            _ours.CreateGroup(path, true);
            return;
        }
        _ours.CreateEntry(path, true);
        Fill(path, *node.AsEntry());
    }

    void Fill(const VaultPath& path, const Entry& entry)
    {
        const std::span<const Field> fields = entry.Fields();
        _ours.ReplaceFields(path, std::vector<Field>(fields.begin(), fields.end()));
        _ours.SetNote(path, entry.Note());
    }

    void CreateTree(const VaultPath& path, const Node& node)
    {
        Create(path, node);
        if (const Group* group = node.AsGroup())
        {
            for (const Node& child : group->Children())
            {
                CreateTree(path.Child(child.Name()), child);
            }
        }
    }

    /**
     * @brief Their version of a path, under a free name beside it: "name (remote)", "name (remote 2)"... A name no
     * side uses, or one where an earlier merge put this very copy.
     */
    VaultPath CopyBeside(const VaultPath& path, const Node& theirs)
    {
        const VaultPath parent = path.Parent();
        for (std::size_t n = 1;; ++n)
        {
            const std::string name = std::string(path.Name()) + " (" + _options.copyLabel +
                                     (n == 1 ? std::string() : " " + std::to_string(n)) + ")";
            const VaultPath candidate = parent.Child(name);
            if (const Node* existing = _ours.Find(candidate))
            {
                if (SameTree(*existing, theirs))
                {
                    return candidate;
                }
                continue;
            }
            if (At(_theirs, candidate) || At(_base, candidate))
            {
                continue; // merged as a path of its own
            }
            CreateTree(candidate, theirs);
            return candidate;
        }
    }

    /// Whether this side changed anything below a path since the base.
    bool ChangedBelow(const VaultPath& path) const
    {
        for (const Index* index : { &_before, &_base })
        {
            for (auto it = index->upper_bound(path); it != index->end() && path.IsAncestorOf(it->first); ++it)
            {
                if (!Same(At(_before, it->first), At(_base, it->first)))
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool Skipped(const VaultPath& path) const
    {
        return std::any_of(_skipped.begin(), _skipped.end(),
                           [&](const VaultPath& root) { return root.IsAncestorOf(path); });
    }

    void Note(MergeEvent event, NodeKind kind, const VaultPath& path, std::optional<VaultPath> copy = std::nullopt)
    {
        _report.notes.push_back({ event, kind, path, std::move(copy) });
        _report.taken += event == MergeEvent::Taken ? 1 : 0;
        _report.conflicts += event == MergeEvent::Conflict ? 1 : 0;
    }

    const Index _base;
    const Index _theirs;
    const Index _before; ///< ours before the merge
    Vault& _ours;
    const MergeOptions& _options;
    std::set<VaultPath> _skipped; ///< subtrees merged whole
    std::vector<VaultPath> _removedGroups;
    MergeReport _report;
};

} // namespace

MergeReport ThreeWayMerge(const Vault& base, const Vault& theirs, Vault& ours, const MergeOptions& options)
{
    return Merger(base, theirs, ours, options).Run();
}

} // namespace pash::core
