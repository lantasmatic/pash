#include <pash/core/Error.h>
#include <pash/core/VaultPath.h>

#include <doctest/doctest.h>

using namespace pash;
using core::InvalidName;
using core::VaultPath;

TEST_CASE("paths are parsed and normalised")
{
    const VaultPath github = VaultPath::Parse("/work/github");
    CHECK(VaultPath().IsRoot());
    CHECK(VaultPath().ToString() == "/");
    CHECK(VaultPath().Name().empty());
    CHECK(github.Depth() == 2);
    CHECK(github.Name() == "github");
    CHECK(github.ToString() == "/work/github");
    CHECK(github.Segments()[0] == "work");

    const VaultPath work = VaultPath::Parse("/work");
    CHECK(VaultPath::Parse("/work//github/") == github);
    CHECK(VaultPath::Parse("github", work) == github);
    CHECK(VaultPath::Parse("./github", work) == github);
    CHECK(VaultPath::Parse("/other/../work/./github") == github);
    CHECK(VaultPath::Parse(".", work) == work);
    CHECK(VaultPath::Parse("..", work).IsRoot());
    CHECK(VaultPath::Parse("../../..", github).IsRoot()); // never above the root
    CHECK(VaultPath::Parse("/..").IsRoot());
    CHECK(VaultPath::Parse("/").IsRoot());
    CHECK(VaultPath::Parse("/", github).IsRoot());
    CHECK(VaultPath::Parse("caf\xC3\xA9").ToString() == "/caf\xC3\xA9");

    CHECK_THROWS_WITH_AS((void)VaultPath::Parse(""), "a path must not be empty", InvalidName);
    CHECK_THROWS_AS((void)VaultPath::Parse("/a/\x01"), InvalidName);
    CHECK_THROWS_AS((void)VaultPath::Parse("/a\xFF"), InvalidName);
}

TEST_CASE("paths can be taken apart and compared")
{
    const VaultPath github = VaultPath::Parse("/work/github");
    const VaultPath work = VaultPath::Parse("/work");
    CHECK(github.Parent() == work);
    CHECK(work.Parent().IsRoot());
    CHECK(VaultPath().Parent().IsRoot());
    CHECK(work.Child("github") == github);
    CHECK_THROWS_AS((void)work.Child("a/b"), InvalidName);
    CHECK_THROWS_AS((void)work.Child(".."), InvalidName);

    CHECK(VaultPath().IsAncestorOf(work));
    CHECK(work.IsAncestorOf(github));
    CHECK_FALSE(work.IsAncestorOf(work));
    CHECK_FALSE(github.IsAncestorOf(work));
    CHECK_FALSE(work.IsAncestorOf(VaultPath::Parse("/workshop")));
    CHECK_FALSE(VaultPath().IsAncestorOf(VaultPath()));

    CHECK(VaultPath::FromSegments({ "work", "github" }) == github);
    CHECK_THROWS_AS((void)VaultPath::FromSegments({ "work", ".." }), InvalidName);

    CHECK(work < github);
    CHECK(VaultPath::Parse("/a") < VaultPath::Parse("/b"));
    CHECK(VaultPath() < work);
}
