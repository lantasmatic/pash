#include <pash/core/Error.h>
#include <pash/core/Names.h>
#include <pash/core/Vault.h>

#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

using namespace pash;
using core::Entry;
using core::Field;
using core::Group;
using core::Node;
using core::NodeKind;
using core::Vault;
using core::VaultPath;
using core::WalkAction;

namespace
{

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

std::vector<std::string> ChildNames(const Group& group)
{
    std::vector<std::string> names;
    for (const Node& child : group.Children())
    {
        names.push_back(child.Name());
    }
    return names;
}

std::vector<std::string> FieldNames(const Entry& entry)
{
    std::vector<std::string> names;
    for (const Field& field : entry.Fields())
    {
        names.push_back(field.name);
    }
    return names;
}

/**
 * @brief A path of the given depth: /d1/d2/.../dN.
 */
VaultPath Deep(std::size_t depth)
{
    VaultPath path;
    for (std::size_t i = 1; i <= depth; ++i)
    {
        path = path.Child("d" + std::to_string(i));
    }
    return path;
}

} // namespace

TEST_CASE("a new vault is just the root group")
{
    const Vault vault;
    CHECK(vault.Root().Empty());
    CHECK(vault.Root().Name().empty());
    CHECK(vault.Root().Parent() == nullptr);
    CHECK(vault.Root().Path().IsRoot());
    CHECK(vault.Root().IsGroup());
    CHECK(&vault.Get(VaultPath()) == &vault.Root());
    CHECK(&vault.GetGroup(VaultPath()) == &vault.Root());
}

TEST_CASE("groups and entries are created, with parents on request")
{
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    const Group& work = vault.GetGroup(P("/work"));
    const Entry& github = vault.GetEntry(P("/work/github"));
    CHECK(work.ChildCount() == 1);
    CHECK(github.Name() == "github");
    CHECK(github.Path() == P("/work/github"));
    CHECK(github.Parent() == &work);
    CHECK(work.Parent() == &vault.Root());
    CHECK(github.Kind() == NodeKind::Entry);
    CHECK(github.AsEntry() == &github);
    CHECK(github.AsGroup() == nullptr);
    CHECK(work.AsGroup() == &work);
    CHECK(github.FieldCount() == 0);

    CHECK_THROWS_WITH_AS(vault.CreateEntry(P("/work/github")), "'/work/github' already exists", core::AlreadyExists);
    CHECK_THROWS_AS(vault.CreateGroup(P("/work/github")), core::AlreadyExists);
    CHECK_THROWS_AS(vault.CreateGroup(P("/work")), core::AlreadyExists);
    CHECK_THROWS_AS(vault.CreateGroup(VaultPath()), core::AlreadyExists);
    CHECK_THROWS_WITH_AS(vault.CreateEntry(P("/home/mail"), false), "no such group '/home'", core::NotFound);
    CHECK(vault.Find(P("/home")) == nullptr); // nothing was created
    CHECK_THROWS_WITH_AS(vault.CreateEntry(P("/work/github/inner")), "'/work/github' is an entry, not a group",
                         core::NotAGroup);

    vault.CreateGroup(P("/home"), false);
    vault.CreateGroup(P("/a/b/c"));
    CHECK(vault.GetGroup(P("/a/b")).Child("c") != nullptr);
}

TEST_CASE("lookups say what is wrong")
{
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    CHECK_THROWS_WITH_AS(vault.Get(P("/work/missing")), "no such group or entry '/work/missing'", core::NotFound);
    CHECK_THROWS_WITH_AS(vault.Get(P("/nope/deeper")), "no such group or entry '/nope'", core::NotFound);
    CHECK_THROWS_WITH_AS(vault.GetGroup(P("/work/github")), "'/work/github' is an entry, not a group", core::NotAGroup);
    CHECK_THROWS_WITH_AS(vault.GetEntry(P("/work")), "'/work' is a group, not an entry", core::NotAnEntry);
    CHECK_THROWS_AS(vault.Get(P("/work/github/deeper")), core::NotAGroup);
    CHECK(vault.Find(P("/work/github/deeper")) == nullptr);
    CHECK(vault.Find(P("/work/missing")) == nullptr);
    CHECK(vault.Find(P("/work/github")) == &vault.GetEntry(P("/work/github")));
}

TEST_CASE("children come groups first, then by byte value")
{
    Vault vault;
    for (const char* name : { "b", "a", "B", "caf\xC3\xA9" })
    {
        vault.CreateEntry(VaultPath().Child(name));
    }
    vault.CreateGroup(P("/z"));
    vault.CreateGroup(P("/c"));

    const Group& root = vault.Root();
    CHECK(ChildNames(root) == std::vector<std::string>{ "c", "z", "B", "a", "b", "caf\xC3\xA9" });
    CHECK(root.Children().size() == 6);
    CHECK(root.Children()[0].Name() == "c");
    CHECK_FALSE(root.Children().empty());
    CHECK(root.Child("a")->IsEntry());
    CHECK(root.Child("z")->IsGroup());
    CHECK(root.Child("q") == nullptr);
}

TEST_CASE("removing")
{
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    vault.CreateEntry(P("/mail"));

    vault.Remove(P("/mail"));
    CHECK(vault.Find(P("/mail")) == nullptr);
    CHECK_THROWS_WITH_AS(vault.Remove(P("/work")), "'/work' is not empty", core::NotEmpty);
    vault.Remove(P("/work"), true);
    CHECK(vault.Root().Empty());

    CHECK_THROWS_AS(vault.Remove(P("/work")), core::NotFound);
    CHECK_THROWS_WITH_AS(vault.Remove(VaultPath(), true), "cannot remove the root group", core::InvalidOperation);
    vault.CreateGroup(P("/empty"));
    vault.Remove(P("/empty"));
    CHECK(vault.Root().Empty());
}

TEST_CASE("moving")
{
    Vault vault;
    vault.CreateEntry(P("/a/x"));
    vault.CreateEntry(P("/a/sub/y"));
    vault.CreateGroup(P("/b/sub"));

    const Entry& x = vault.GetEntry(P("/a/x"));
    CHECK(vault.Move(P("/a/x"), P("/b")) == P("/b/x"));
    CHECK(vault.Find(P("/a/x")) == nullptr);
    CHECK(&vault.GetEntry(P("/b/x")) == &x); // the node itself moved
    CHECK(x.Path() == P("/b/x"));

    const auto revision = vault.Revision();
    CHECK(vault.Move(P("/b/x"), P("/b")) == P("/b/x")); // already there
    CHECK(vault.Revision() == revision);

    CHECK_THROWS_WITH_AS(vault.Move(P("/a"), P("/a/sub")), "cannot move '/a' into itself", core::InvalidOperation);
    CHECK_THROWS_AS(vault.Move(P("/a"), P("/a")), core::InvalidOperation);
    CHECK_THROWS_WITH_AS(vault.Move(P("/a/sub"), P("/b")), "'/b/sub' already exists", core::AlreadyExists);
    CHECK_THROWS_AS(vault.Move(VaultPath(), P("/b")), core::InvalidOperation);
    CHECK_THROWS_AS(vault.Move(P("/a/sub"), P("/b/x")), core::NotAGroup);
    CHECK_THROWS_AS(vault.Move(P("/missing"), P("/b")), core::NotFound);
    CHECK(vault.Revision() == revision);

    CHECK(vault.Move(P("/a/sub"), VaultPath()) == P("/sub"));
    CHECK(vault.GetEntry(P("/sub/y")).Path() == P("/sub/y"));
}

TEST_CASE("moving to a new path moves and renames in one step")
{
    Vault vault;
    vault.CreateEntry(P("/a/x"));
    vault.CreateEntry(P("/a/sub/y"));
    vault.CreateEntry(P("/b/x"));

    // Across groups, under a new name: Move() then Rename() would clash on /b/x on the way.
    const Entry& x = vault.GetEntry(P("/a/x"));
    CHECK(vault.MoveTo(P("/a/x"), P("/b/z")) == P("/b/z"));
    CHECK(&vault.GetEntry(P("/b/z")) == &x);
    CHECK(vault.Find(P("/a/x")) == nullptr);
    CHECK(vault.GetGroup(P("/b")).Children()[0].Name() == "x"); // still sorted

    // Within a group it is a rename; a group takes its subtree along.
    CHECK(vault.MoveTo(P("/a/sub"), P("/a/renamed")) == P("/a/renamed"));
    CHECK(vault.GetEntry(P("/a/renamed/y")).Path() == P("/a/renamed/y"));
    CHECK(vault.MoveTo(P("/a/renamed"), P("/top")) == P("/top"));
    CHECK(vault.Find(P("/top/y")) != nullptr);

    const auto revision = vault.Revision();
    CHECK(vault.MoveTo(P("/top"), P("/top")) == P("/top")); // where it is
    CHECK_THROWS_WITH_AS(vault.MoveTo(P("/top"), P("/top/inner")), "cannot move '/top' into itself",
                         core::InvalidOperation);
    CHECK_THROWS_WITH_AS(vault.MoveTo(P("/b/z"), P("/b/x")), "'/b/x' already exists", core::AlreadyExists);
    CHECK_THROWS_AS(vault.MoveTo(P("/b/z"), P("/missing/z")), core::NotFound);
    CHECK_THROWS_AS(vault.MoveTo(P("/b/z"), P("/b/x/z")), core::NotAGroup);
    CHECK_THROWS_AS(vault.MoveTo(P("/nowhere"), P("/b/w")), core::NotFound);
    CHECK_THROWS_AS(vault.MoveTo(VaultPath(), P("/r")), core::InvalidOperation);
    CHECK_THROWS_AS(vault.MoveTo(P("/b/z"), VaultPath()), core::AlreadyExists);
    CHECK_THROWS_AS(vault.MoveTo(P("/top"), Deep(core::kMaxDepth)), core::NotFound);
    CHECK(vault.Revision() == revision); // every refusal changed nothing
}

TEST_CASE("renaming re-sorts and keeps the subtree")
{
    Vault vault;
    vault.CreateEntry(P("/a"));
    vault.CreateEntry(P("/m"));
    vault.CreateEntry(P("/g/inner"));

    vault.Rename(P("/a"), "z");
    CHECK(ChildNames(vault.Root()) == std::vector<std::string>{ "g", "m", "z" });

    vault.Rename(P("/g"), "group");
    CHECK(vault.GetEntry(P("/group/inner")).Path() == P("/group/inner"));

    const auto revision = vault.Revision();
    vault.Rename(P("/m"), "m");
    CHECK(vault.Revision() == revision);

    CHECK_THROWS_WITH_AS(vault.Rename(P("/m"), "z"), "'/z' already exists", core::AlreadyExists);
    CHECK_THROWS_AS(vault.Rename(P("/m"), "a/b"), core::InvalidName);
    CHECK_THROWS_AS(vault.Rename(VaultPath(), "x"), core::InvalidOperation);
    CHECK_THROWS_AS(vault.Rename(P("/missing"), "x"), core::NotFound);
}

TEST_CASE("fields are set, addressed by name or position, and keep their order")
{
    Vault vault;
    const VaultPath github = P("/work/github");
    vault.CreateEntry(github);

    vault.SetField(github, "username", "tony");
    vault.SetField(github, "password", "s3cret");
    vault.SetField(github, "note", "x", true);
    const Entry& entry = vault.GetEntry(github);
    CHECK(FieldNames(entry) == std::vector<std::string>{ "username", "password", "note" });
    CHECK_FALSE(entry.GetField("username").sensitive); // guessed
    CHECK(entry.GetField("password").sensitive);       // guessed
    CHECK(entry.GetField("note").sensitive);           // explicit

    vault.SetField(github, "username", "anthony");
    CHECK(entry.GetField("0").value == "anthony");
    CHECK_FALSE(entry.GetField("0").sensitive); // kept

    vault.SetField(github, "1", "n3w");
    CHECK(vault.GetField(github, "password").value == "n3w");
    CHECK(vault.GetField(github, "password").sensitive);
    vault.SetField(github, "password", "n3w", false);
    CHECK_FALSE(vault.GetField(github, "password").sensitive);

    CHECK(entry.IndexOf("note") == 2u);
    CHECK(entry.IndexOf("2") == 2u);
    CHECK(entry.IndexOf("02") == 2u);
    CHECK_FALSE(entry.IndexOf("3"));
    CHECK_FALSE(entry.IndexOf("#0"));
    CHECK_FALSE(entry.IndexOf("99999999999999999999999999"));
    CHECK(entry.FindField("missing") == nullptr);
    CHECK_THROWS_WITH_AS(entry.GetField("missing"), "no field 'missing' in '/work/github'", core::NotFound);

    CHECK_THROWS_WITH_AS(vault.SetField(github, "9", "x"), "no field '9' in '/work/github'", core::NotFound);
    CHECK_THROWS_AS(vault.SetField(github, "", "x"), core::InvalidName);
    CHECK_THROWS_AS(vault.SetField(github, "bad", "nul\x01"), core::InvalidValue);
    CHECK_THROWS_AS(vault.SetField(P("/work"), "x", "y"), core::NotAnEntry);
    CHECK_THROWS_AS(vault.SetField(P("/nope"), "x", "y"), core::NotFound);
    CHECK(entry.FieldCount() == 3);
}

TEST_CASE("fields are removed, renamed, moved and marked")
{
    Vault vault;
    const VaultPath e = P("/e");
    vault.CreateEntry(e);
    for (const char* name : { "a", "b", "c", "d" })
    {
        vault.SetField(e, name, std::string("value of ") + name);
    }
    const Entry& entry = vault.GetEntry(e);

    vault.RemoveField(e, "0");
    CHECK(FieldNames(entry) == std::vector<std::string>{ "b", "c", "d" });
    CHECK(entry.GetField("b").value == "value of b");
    CHECK_THROWS_AS(vault.RemoveField(e, "a"), core::NotFound);

    vault.RenameField(e, "c", "pin");
    CHECK(FieldNames(entry) == std::vector<std::string>{ "b", "pin", "d" });
    CHECK(entry.GetField("pin").value == "value of c");
    CHECK_FALSE(entry.GetField("pin").sensitive); // renaming does not guess again
    CHECK_THROWS_WITH_AS(vault.RenameField(e, "pin", "b"), "field 'b' already exists in '/e'", core::AlreadyExists);
    CHECK_THROWS_AS(vault.RenameField(e, "pin", "3"), core::InvalidName);

    vault.MoveField(e, "d", 0);
    CHECK(FieldNames(entry) == std::vector<std::string>{ "d", "b", "pin" });
    vault.MoveField(e, "0", 2);
    CHECK(FieldNames(entry) == std::vector<std::string>{ "b", "pin", "d" });
    CHECK(entry.GetField("d").value == "value of d");
    CHECK_THROWS_AS(vault.MoveField(e, "d", 3), core::InvalidValue);

    vault.SetSensitive(e, "b", true);
    CHECK(entry.GetField("b").sensitive);
    CHECK_THROWS_AS(vault.SetSensitive(e, "zzz", true), core::NotFound);
}

TEST_CASE("all fields are replaced at once, or none")
{
    Vault vault;
    const VaultPath e = P("/e");
    vault.CreateEntry(e);
    vault.SetField(e, "user", "tony");
    vault.SetField(e, "password", "s3cret");
    const Entry& entry = vault.GetEntry(e);

    const auto revision = vault.Revision();
    vault.ReplaceFields(e, { { "user", "tony", false }, { "password", "s3cret", true } });
    CHECK(vault.Revision() == revision); // the same fields

    vault.ReplaceFields(e, { { "pin", "1234", false }, { "user", "anthony", false }, { "url", "x", true } });
    CHECK(vault.Revision() != revision);
    CHECK(FieldNames(entry) == std::vector<std::string>{ "pin", "user", "url" });
    CHECK_FALSE(entry.GetField("pin").sensitive); // as given, never guessed
    CHECK(entry.GetField("url").sensitive);
    CHECK(entry.GetField("user").value == "anthony");

    const std::vector<std::string> before = FieldNames(entry);
    CHECK_THROWS_WITH_AS(vault.ReplaceFields(e, { { "a", "1", false }, { "a", "2", false } }),
                         "field 'a' is given twice", core::AlreadyExists);
    CHECK_THROWS_AS(vault.ReplaceFields(e, { { "a", "1", false }, { "3", "2", false } }), core::InvalidName);
    CHECK_THROWS_AS(vault.ReplaceFields(e, { { "a", "nul\x01", false } }), core::InvalidValue);
    CHECK_THROWS_AS(vault.ReplaceFields(P("/missing"), {}), core::NotFound);
    CHECK(FieldNames(entry) == before);

    vault.ReplaceFields(e, {});
    CHECK(entry.FieldCount() == 0);
}

TEST_CASE("an entry has an optional note of any number of lines")
{
    Vault vault;
    const VaultPath e = P("/e");
    vault.CreateEntry(e);
    const Entry& entry = vault.GetEntry(e);
    CHECK(entry.Note().empty());

    auto revision = vault.Revision();
    vault.SetNote(e, "Recovery codes are in\nthe safe.\r\n\tAsk Bob.");
    CHECK(entry.Note() == "Recovery codes are in\nthe safe.\r\n\tAsk Bob.");
    CHECK(vault.Revision() != revision);
    revision = vault.Revision();
    vault.SetNote(e, "Recovery codes are in\nthe safe.\r\n\tAsk Bob.");
    CHECK(vault.Revision() == revision);

    CHECK_THROWS_AS(vault.SetNote(e, "esc\x1b[31m"), core::InvalidValue);
    CHECK_THROWS_AS(vault.SetNote(e, "\xFF"), core::InvalidValue);
    CHECK_THROWS_AS(vault.SetNote(P("/missing"), "x"), core::NotFound);
    CHECK_THROWS_AS(vault.SetNote(VaultPath(), "x"), core::NotAnEntry);
    CHECK(entry.Note().starts_with("Recovery"));

    // Copies keep it: transactions and merges go through them.
    Vault copy = vault;
    CHECK(copy.GetEntry(e).Note() == entry.Note());

    vault.SetNote(e, "");
    CHECK(entry.Note().empty());
    CHECK(copy.GetEntry(e).Note().starts_with("Recovery"));
}

TEST_CASE("the revision counts real changes only")
{
    Vault vault;
    auto revision = vault.Revision();
    const auto changed = [&] {
        const bool result = vault.Revision() != revision;
        revision = vault.Revision();
        return result;
    };

    vault.CreateEntry(P("/e"));
    CHECK(changed());
    vault.SetField(P("/e"), "k", "v");
    CHECK(changed());
    vault.SetField(P("/e"), "k", "v");
    CHECK_FALSE(changed());
    vault.SetField(P("/e"), "k", "v", true);
    CHECK(changed()); // only the flag
    vault.SetSensitive(P("/e"), "k", true);
    CHECK_FALSE(changed());
    vault.MoveField(P("/e"), "k", 0);
    CHECK_FALSE(changed());
    vault.RenameField(P("/e"), "k", "k");
    CHECK_FALSE(changed());
    CHECK_THROWS(vault.CreateEntry(P("/e")));
    CHECK_FALSE(changed());
    vault.Remove(P("/e"));
    CHECK(changed());
}

TEST_CASE("copies are deep and moves leave an empty vault")
{
    Vault original;
    original.CreateEntry(P("/work/github"));
    original.SetField(P("/work/github"), "password", "s3cret");

    Vault copy(original);
    CHECK(copy.Revision() == original.Revision());
    copy.SetField(P("/work/github"), "password", "changed");
    copy.CreateEntry(P("/work/gitlab"));
    CHECK(original.GetField(P("/work/github"), "password").value == "s3cret");
    CHECK(original.Find(P("/work/gitlab")) == nullptr);
    // The copy's nodes point into the copy.
    CHECK(copy.GetEntry(P("/work/github")).Parent() == &copy.GetGroup(P("/work")));
    CHECK(copy.GetGroup(P("/work")).Parent() == &copy.Root());

    Vault moved(std::move(copy));
    CHECK(copy.Root().Empty()); // NOLINT(bugprone-use-after-move): the moved-from state is specified
    CHECK(moved.GetGroup(P("/work")).Parent() == &moved.Root());
    CHECK(moved.GetField(P("/work/github"), "password").value == "changed");

    const auto before = original.Revision();
    original = moved;
    CHECK(original.Revision() == before + 1);
    CHECK(original.GetField(P("/work/github"), "password").value == "changed");
    CHECK(original.GetGroup(P("/work")).Parent() == &original.Root());

    Vault target;
    target.CreateEntry(P("/old"));
    target = std::move(moved);
    CHECK(target.Find(P("/old")) == nullptr);
    CHECK(target.GetEntry(P("/work/gitlab")).Parent()->Parent() == &target.Root());
    CHECK(moved.Root().Empty()); // NOLINT(bugprone-use-after-move)
}

TEST_CASE("walking visits parents before children, in order")
{
    Vault vault;
    vault.CreateEntry(P("/a/x"));
    vault.CreateEntry(P("/a/b/y"));
    vault.CreateEntry(P("/c"));

    // No node here is named "-", so it means "none".
    const auto walk = [&](const VaultPath& from, std::string_view stopAt, std::string_view skip) {
        std::vector<std::string> visited;
        vault.Walk(from, [&](const Node& node, std::size_t depth) {
            visited.push_back(std::to_string(depth) + ":" + node.Name());
            if (node.Name() == stopAt)
            {
                return WalkAction::Stop;
            }
            return node.Name() == skip ? WalkAction::SkipChildren : WalkAction::Continue;
        });
        return visited;
    };

    using List = std::vector<std::string>;
    CHECK(walk(VaultPath(), "-", "-") == List{ "0:", "1:a", "2:b", "3:y", "2:x", "1:c" });
    CHECK(walk(VaultPath(), "-", "a") == List{ "0:", "1:a", "1:c" });
    CHECK(walk(VaultPath(), "y", "-") == List{ "0:", "1:a", "2:b", "3:y" });
    CHECK(walk(P("/a/b"), "-", "-") == List{ "0:b", "1:y" });
    CHECK(walk(P("/c"), "-", "-") == List{ "0:c" });
    CHECK_THROWS_AS(walk(P("/missing"), "-", "-"), core::NotFound);
}

TEST_CASE("merging combines groups and refuses clashes before changing anything")
{
    Vault target;
    target.CreateEntry(P("/work/github"));
    target.SetField(P("/work/github"), "user", "tony");
    target.CreateGroup(P("/work/old"));

    Vault source;
    source.CreateEntry(P("/work/gitlab"));
    source.SetField(P("/work/gitlab"), "password", "x");
    source.CreateEntry(P("/work/old/legacy"));
    source.CreateEntry(P("/home/mail"));

    const auto revision = target.Revision();
    target.Merge(source, VaultPath());
    CHECK(target.Revision() == revision + 1);
    CHECK(target.GetField(P("/work/gitlab"), "password").value == "x");
    CHECK(target.Find(P("/work/old/legacy")) != nullptr);
    CHECK(target.Find(P("/home/mail")) != nullptr);
    CHECK(target.GetField(P("/work/github"), "user").value == "tony");
    CHECK(target.GetEntry(P("/home/mail")).Parent()->Parent() == &target.Root());

    target.CreateGroup(P("/imported"));
    target.Merge(source, P("/imported"));
    CHECK(target.Find(P("/imported/work/gitlab")) != nullptr);

    SUBCASE("an entry clash")
    {
        Vault clash;
        clash.CreateEntry(P("/work/new"));
        clash.CreateEntry(P("/work/github"));
        const auto before = target.Revision();
        CHECK_THROWS_WITH_AS(target.Merge(clash, VaultPath()), "'/work/github' already exists", core::AlreadyExists);
        CHECK(target.Find(P("/work/new")) == nullptr);
        CHECK(target.Revision() == before);
    }
    SUBCASE("a group against an entry")
    {
        Vault clash;
        clash.CreateGroup(P("/work/github"));
        CHECK_THROWS_AS(target.Merge(clash, VaultPath()), core::AlreadyExists);
    }
    SUBCASE("into something that is not a group")
    {
        CHECK_THROWS_AS(target.Merge(source, P("/work/github")), core::NotAGroup);
        CHECK_THROWS_AS(target.Merge(source, P("/nope")), core::NotFound);
    }
    SUBCASE("a vault into itself")
    {
        target.CreateGroup(P("/copy"));
        target.Merge(target, P("/copy"));
        CHECK(target.GetField(P("/copy/work/github"), "user").value == "tony");
        CHECK(target.Find(P("/copy/copy")) != nullptr);
        CHECK(target.Find(P("/copy/copy/work")) == nullptr); // copied before merging
    }
    SUBCASE("an empty source changes nothing")
    {
        const auto before = target.Revision();
        target.Merge(Vault(), VaultPath());
        CHECK(target.Revision() == before);
    }
}

TEST_CASE("nesting is limited to kMaxDepth everywhere")
{
    Vault vault;
    vault.CreateEntry(Deep(core::kMaxDepth));
    CHECK_THROWS_AS(vault.CreateEntry(Deep(core::kMaxDepth + 1)), core::InvalidOperation);
    CHECK_THROWS_AS(vault.CreateGroup(Deep(core::kMaxDepth + 1)), core::InvalidOperation);

    // A two-level subtree into a group at depth kMaxDepth - 1 would reach kMaxDepth + 1.
    vault.CreateEntry(P("/g/sub"));
    const VaultPath deepGroup = Deep(core::kMaxDepth - 1);
    CHECK_THROWS_AS(vault.Move(P("/g"), deepGroup), core::InvalidOperation);
    CHECK(vault.Find(P("/g/sub")) != nullptr);
    CHECK(vault.Move(P("/g/sub"), deepGroup).Depth() == core::kMaxDepth);
    vault.CreateEntry(P("/g/again"));
    CHECK_THROWS_AS(vault.MoveTo(P("/g"), deepGroup.Child("g")), core::InvalidOperation); // the same for MoveTo
    CHECK(vault.Find(P("/g/again")) != nullptr);

    Vault source;
    source.CreateEntry(P("/x/y"));
    CHECK_THROWS_AS(vault.Merge(source, deepGroup), core::InvalidOperation);
    source.Remove(P("/x"), true);
    source.CreateEntry(P("/x"));
    vault.Merge(source, deepGroup);
}

TEST_CASE("node references survive unrelated changes")
{
    Vault vault;
    vault.CreateEntry(P("/keep"));
    const Entry& keep = vault.GetEntry(P("/keep"));
    for (int i = 0; i < 100; ++i)
    {
        vault.CreateEntry(VaultPath().Child("e" + std::to_string(i)));
    }
    vault.Remove(P("/e50"));
    vault.Rename(P("/e7"), "renamed");
    CHECK(&vault.GetEntry(P("/keep")) == &keep);
    CHECK(keep.Name() == "keep");
}
