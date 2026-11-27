#include <pash/core/ThreeWayMerge.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

using namespace pash;
using core::MergeEvent;
using core::MergeReport;
using core::NodeKind;
using core::Vault;
using core::VaultPath;

namespace
{

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

void Entry(Vault& vault, std::string_view path, std::string_view password = "pw")
{
    vault.CreateEntry(P(path));
    vault.SetField(P(path), "user", "me");
    vault.SetField(P(path), "password", std::string(password));
}

std::string Password(const Vault& vault, std::string_view path)
{
    return vault.GetField(P(path), "password").value;
}

bool Has(const Vault& vault, std::string_view path)
{
    return vault.Find(P(path)) != nullptr;
}

bool IsGroup(const Vault& vault, std::string_view path)
{
    const core::Node* node = vault.Find(P(path));
    return node && node->IsGroup();
}

/// "event path" for every note, in order, for compact checks.
std::vector<std::string> Notes(const MergeReport& report)
{
    std::vector<std::string> notes;
    for (const core::MergeNote& note : report.notes)
    {
        std::string text;
        switch (note.event)
        {
        case MergeEvent::Taken:
            text = "taken ";
            break;
        case MergeEvent::Conflict:
            text = "conflict ";
            break;
        case MergeEvent::Restored:
            text = "restored ";
            break;
        case MergeEvent::Kept:
            text = "kept ";
            break;
        }
        text += note.path.ToString();
        if (note.copy)
        {
            text += " -> " + note.copy->ToString();
        }
        notes.push_back(text);
    }
    return notes;
}

using Strings = std::vector<std::string>;

/// A base both sides start from: /a, and /g with /g/b and /g/c.
Vault Base()
{
    Vault vault;
    Entry(vault, "/a");
    Entry(vault, "/g/b");
    Entry(vault, "/g/c");
    return vault;
}

} // namespace

TEST_CASE("what changed on their side only is taken")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    theirs.SetField(P("/a"), "password", "changed");
    Entry(theirs, "/g/d");
    theirs.Remove(P("/g/c"));
    theirs.CreateGroup(P("/empty"));

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "taken /a", "taken /empty", "taken /g/c", "taken /g/d" });
    CHECK(report.taken == 4);
    CHECK(report.conflicts == 0);
    CHECK(Password(ours, "/a") == "changed");
    CHECK(Has(ours, "/g/d"));
    CHECK_FALSE(Has(ours, "/g/c"));
    CHECK(IsGroup(ours, "/empty"));
}

TEST_CASE("what changed on our side only, or alike on both, stays, and nothing else changes")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.SetField(P("/a"), "password", "ours");
    ours.Remove(P("/g/c"));
    Entry(ours, "/both", "same");
    Entry(theirs, "/both", "same");

    const std::uint64_t revision = ours.Revision();
    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(report.notes.empty());
    CHECK(ours.Revision() == revision); // nothing to take: nothing to save
    CHECK(Password(ours, "/a") == "ours");
    CHECK_FALSE(Has(ours, "/g/c"));
}

TEST_CASE("an entry both sides changed keeps both versions")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.SetField(P("/a"), "password", "ours");
    theirs.SetField(P("/a"), "password", "theirs");
    Entry(ours, "/g/new", "ours"); // added on both sides, differently
    Entry(theirs, "/g/new", "theirs");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "conflict /a -> /a (remote)", "conflict /g/new -> /g/new (remote)" });
    CHECK(report.conflicts == 2);
    CHECK(Password(ours, "/a") == "ours");
    CHECK(Password(ours, "/a (remote)") == "theirs");
    CHECK(Password(ours, "/g/new") == "ours");
    CHECK(Password(ours, "/g/new (remote)") == "theirs");
}

TEST_CASE("an entry is merged whole: its field order, sensitive flags and note count")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    theirs.MoveField(P("/a"), "password", 0);
    theirs.SetSensitive(P("/g/b"), "user", true);
    theirs.SetNote(P("/g/c"), "a note");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(report.taken == 3);
    CHECK(ours.GetEntry(P("/a")).Fields().front().name == "password");
    CHECK(ours.GetField(P("/g/b"), "user").sensitive);
    CHECK(ours.GetEntry(P("/g/c")).Note() == "a note");

    // Both changed, in different ways: one entry, so a conflict, even though a field-by-field merge would not be.
    Vault mine = base;
    Vault other = base;
    mine.SetField(P("/a"), "user", "someone");
    other.SetNote(P("/a"), "other's note");
    CHECK(core::ThreeWayMerge(base, other, mine).conflicts == 1);
}

TEST_CASE("removed on one side and changed on the other: the change wins")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.Remove(P("/a"));
    theirs.SetField(P("/a"), "password", "theirs");
    theirs.Remove(P("/g/b"));
    ours.SetField(P("/g/b"), "password", "ours");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "restored /a", "kept /g/b" });
    CHECK(Password(ours, "/a") == "theirs");
    CHECK(Password(ours, "/g/b") == "ours");
}

TEST_CASE("a group removed on their side goes only once nothing of ours is left in it")
{
    const Vault base = Base();

    SUBCASE("nothing of ours in it: it goes, with its entries")
    {
        Vault theirs = base;
        Vault ours = base;
        theirs.Remove(P("/g"), true);
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "taken /g", "taken /g/b", "taken /g/c" });
        CHECK_FALSE(Has(ours, "/g"));
    }
    SUBCASE("an entry of ours added in it: it stays, with that entry only")
    {
        Vault theirs = base;
        Vault ours = base;
        theirs.Remove(P("/g"), true);
        Entry(ours, "/g/mine");
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "kept /g", "taken /g/b", "taken /g/c" });
        CHECK(Has(ours, "/g/mine"));
        CHECK_FALSE(Has(ours, "/g/b"));
    }
    SUBCASE("removed on our side, added to on theirs: it comes back with what they added")
    {
        Vault theirs = base;
        Vault ours = base;
        ours.Remove(P("/g"), true);
        Entry(theirs, "/g/new");
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "taken /g/new" });
        CHECK(Has(ours, "/g/new"));
        CHECK_FALSE(Has(ours, "/g/b"));
    }
}

TEST_CASE("a group on one side and an entry on the other")
{
    const Vault base = Base();

    SUBCASE("both added: ours stays, and their group goes beside it, whole")
    {
        Vault theirs = base;
        Vault ours = base;
        Entry(ours, "/x");
        Entry(theirs, "/x/inner", "theirs");
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "conflict /x -> /x (remote)" });
        CHECK(ours.Find(P("/x"))->IsEntry());
        CHECK(Password(ours, "/x (remote)/inner") == "theirs");
    }
    SUBCASE("an entry became a group there: taken, with what is in it")
    {
        Vault theirs = base;
        Vault ours = base;
        theirs.Remove(P("/a"));
        Entry(theirs, "/a/inner");
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "taken /a", "taken /a/inner" });
        CHECK(IsGroup(ours, "/a"));
        CHECK(Has(ours, "/a/inner"));
    }
    SUBCASE("a group became an entry there: taken, unless ours changed something in it")
    {
        Vault theirs = base;
        theirs.Remove(P("/g"), true);
        Entry(theirs, "/g", "theirs");

        Vault ours = base;
        CHECK(Notes(core::ThreeWayMerge(base, theirs, ours)) == Strings{ "taken /g" });
        CHECK(Password(ours, "/g") == "theirs");

        Vault changed = base;
        changed.SetField(P("/g/b"), "password", "ours");
        const MergeReport report = core::ThreeWayMerge(base, theirs, changed);
        CHECK(Notes(report).front() == "conflict /g -> /g (remote)");
        CHECK(Password(changed, "/g/b") == "ours");
        CHECK(Password(changed, "/g (remote)") == "theirs");
    }
    SUBCASE("we made an entry of a group they changed something in: their group goes beside our entry")
    {
        Vault theirs = base;
        Vault ours = base;
        ours.Remove(P("/g"), true);
        Entry(ours, "/g", "ours");
        theirs.SetField(P("/g/b"), "password", "theirs");
        const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
        CHECK(Notes(report) == Strings{ "conflict /g -> /g (remote)" });
        CHECK(Password(ours, "/g") == "ours");
        CHECK(Password(ours, "/g (remote)/b") == "theirs");
        CHECK(Has(ours, "/g (remote)/c"));
    }
}

TEST_CASE("a rename is a removal and an addition, so nothing is lost")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.Rename(P("/a"), "renamed");
    theirs.SetField(P("/a"), "password", "theirs");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "restored /a" });
    CHECK(Password(ours, "/renamed") == "pw");
    CHECK(Password(ours, "/a") == "theirs");
}

TEST_CASE("copies take a free name, and merging twice changes nothing more")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.SetField(P("/a"), "password", "ours");
    theirs.SetField(P("/a"), "password", "theirs");
    Entry(ours, "/a (remote)", "taken already"); // ours, not a copy

    core::MergeOptions options;
    CHECK(Notes(core::ThreeWayMerge(base, theirs, ours, options)) == Strings{ "conflict /a -> /a (remote 2)" });
    CHECK(Password(ours, "/a (remote)") == "taken already");
    CHECK(Password(ours, "/a (remote 2)") == "theirs");

    const std::uint64_t revision = ours.Revision();
    CHECK(Notes(core::ThreeWayMerge(base, theirs, ours, options)) == Strings{ "conflict /a -> /a (remote 2)" });
    CHECK(ours.Revision() == revision);
    CHECK_FALSE(Has(ours, "/a (remote 3)"));

    options.copyLabel = "other device";
    Vault labelled = base;
    labelled.SetField(P("/a"), "password", "ours");
    CHECK(core::ThreeWayMerge(base, theirs, labelled, options).notes.front().copy == P("/a (other device)"));
}

TEST_CASE("a copy's name stays clear of paths the other side has")
{
    const Vault base = Base();
    Vault theirs = base;
    Vault ours = base;
    ours.SetField(P("/a"), "password", "ours");
    theirs.SetField(P("/a"), "password", "theirs");
    Entry(theirs, "/a (remote)", "their own entry");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "conflict /a -> /a (remote 2)", "taken /a (remote)" });
    CHECK(Password(ours, "/a (remote)") == "their own entry");
    CHECK(Password(ours, "/a (remote 2)") == "theirs");
}

TEST_CASE("with an empty base, what both sides have is added on both")
{
    const Vault base;
    Vault ours;
    Vault theirs;
    Entry(ours, "/a", "ours");
    Entry(ours, "/only-ours");
    Entry(theirs, "/a", "theirs");
    Entry(theirs, "/only-theirs");
    Entry(ours, "/same", "x");
    Entry(theirs, "/same", "x");

    const MergeReport report = core::ThreeWayMerge(base, theirs, ours);
    CHECK(Notes(report) == Strings{ "conflict /a -> /a (remote)", "taken /only-theirs" });
    CHECK(Has(ours, "/only-ours"));
    CHECK(Has(ours, "/only-theirs"));
    CHECK(Password(ours, "/a (remote)") == "theirs");
}
