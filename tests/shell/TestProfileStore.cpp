#include "ShellTest.h"

#include <pash/core/Error.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef PASH_PLATFORM_POSIX
#include <sys/stat.h>
#endif

using namespace pash;
using namespace pash::shell;
using pash::shell::test::TestHome;

namespace
{

std::vector<std::string> Names(const std::vector<ProfileEntry>& entries)
{
    std::vector<std::string> names;
    for (const ProfileEntry& entry : entries)
    {
        names.push_back(entry.name);
    }
    return names;
}

} // namespace

TEST_CASE("profile names are 1 to 32 letters, digits, '-' and '_'")
{
    CHECK(ProfileStore::IsValidName("alice"));
    CHECK(ProfileStore::IsValidName("Work_2-x"));
    CHECK(ProfileStore::IsValidName(std::string(32, 'a')));
    CHECK_FALSE(ProfileStore::IsValidName(""));
    CHECK_FALSE(ProfileStore::IsValidName(std::string(33, 'a')));
    CHECK_FALSE(ProfileStore::IsValidName("a b"));
    CHECK_FALSE(ProfileStore::IsValidName("a.b"));
    CHECK_FALSE(ProfileStore::IsValidName(".."));
    CHECK_FALSE(ProfileStore::IsValidName("a/b"));
    CHECK_FALSE(ProfileStore::IsValidName("caf\xC3\xA9"));
    CHECK_THROWS_AS(ProfileStore::ValidateName("a b"), core::InvalidName);
}

TEST_CASE("a missing vault directory means no profiles")
{
    TestHome home;
    CHECK(home.profiles.List().empty());
    CHECK_FALSE(home.profiles.Find("alice"));
    CHECK(home.profiles.NameList().empty());
}

TEST_CASE("CreateDirectory makes private directories, and List finds them sorted")
{
    TestHome home;
    const std::filesystem::path bob = home.profiles.CreateDirectory("bob");
    home.profiles.CreateDirectory("alice");
    CHECK(bob == home.profiles.Root() / "bob");
    CHECK(std::filesystem::is_directory(bob));
    CHECK(Names(home.profiles.List()) == std::vector<std::string>{ "alice", "bob" });
    CHECK(home.profiles.NameList() == "alice, bob");
    CHECK(home.profiles.Find("alice")->state == ProfileState::Empty);

#ifdef PASH_PLATFORM_POSIX
    struct stat info = {};
    REQUIRE(stat(bob.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
    REQUIRE(stat(home.profiles.Root().c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
#endif
}

TEST_CASE("profile names are unique ignoring case")
{
    TestHome home;
    home.profiles.CreateDirectory("alice");
    CHECK_THROWS_AS(home.profiles.CreateDirectory("alice"), core::AlreadyExists);
    CHECK_THROWS_AS(home.profiles.CreateDirectory("Alice"), core::AlreadyExists);
    CHECK_THROWS_AS(home.profiles.CreateDirectory("bad name"), core::InvalidName);

    CHECK_FALSE(home.profiles.Find("Alice"));
    REQUIRE(home.profiles.FindIgnoringCase("ALICE"));
    CHECK(home.profiles.FindIgnoringCase("ALICE")->name == "alice");
}

TEST_CASE("List tells ready, empty and PassBashPro profiles apart, and skips other files")
{
    TestHome home;
    home.CreateProfile("ready", "password1");
    home.profiles.CreateDirectory("empty");
    home.profiles.CreateDirectory("old");
    std::ofstream(home.profiles.Root() / "old" / "config") << "x";
    std::ofstream(home.profiles.Root() / "old" / "data") << "x";
    std::ofstream(home.profiles.Root() / "stray-file") << "x";
    std::filesystem::create_directory(home.profiles.Root() / "not.a.name");

    const std::vector<ProfileEntry> profiles = home.profiles.List();
    REQUIRE(Names(profiles) == std::vector<std::string>{ "empty", "old", "ready" });
    CHECK(profiles[0].state == ProfileState::Empty);
    CHECK(profiles[1].state == ProfileState::Legacy);
    CHECK(profiles[2].state == ProfileState::Ready);
}

TEST_CASE("Rename moves a profile, refuses clashes and allows a change of case")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    home.profiles.CreateDirectory("bob");

    CHECK_THROWS_AS(home.profiles.Rename("alice", "Bob"), core::AlreadyExists);
    CHECK_THROWS_AS(home.profiles.Rename("nobody", "carol"), core::NotFound);
    CHECK_THROWS_AS(home.profiles.Rename("alice", "bad name"), core::InvalidName);

    home.profiles.Rename("alice", "carol");
    CHECK(Names(home.profiles.List()) == std::vector<std::string>{ "bob", "carol" });
    CHECK(home.profiles.Find("carol")->state == ProfileState::Ready);

    home.profiles.Rename("carol", "Carol");
    CHECK(Names(home.profiles.List()) == std::vector<std::string>{ "Carol", "bob" });
    home.profiles.Rename("Carol", "Carol"); // a no-op
}

TEST_CASE("RemoveDirectory removes the profile with everything in it")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    std::filesystem::create_directories(home.profiles.Root() / "alice" / "archive");
    home.profiles.RemoveDirectory("alice");
    CHECK(home.profiles.List().empty());
    CHECK_THROWS_AS(home.profiles.RemoveDirectory("alice"), core::NotFound);
}

TEST_CASE("a staging directory is private and hidden, and publishing it checks what it holds")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    CHECK_THROWS_AS((void)home.profiles.CreateStaging("a b"), core::InvalidName);
    CHECK_THROWS_AS((void)home.profiles.CreateStaging("ALICE"), core::AlreadyExists);

    const std::filesystem::path staging = home.profiles.CreateStaging("bob");
    CHECK(std::filesystem::is_directory(staging));
    CHECK(std::filesystem::is_empty(staging));
    CHECK(staging.parent_path() == home.profiles.Root());
    CHECK(staging.filename().string().starts_with(".pash-new-bob-"));
#ifdef PASH_PLATFORM_POSIX
    struct stat info = {};
    REQUIRE(stat(staging.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
#endif
    CHECK(Names(home.profiles.List()) == std::vector<std::string>{ "alice" });
    CHECK_FALSE(home.profiles.Find("bob"));
    CHECK(home.profiles.CreateStaging("bob") != staging); // two at a time do not meet

    CHECK_THROWS_AS((void)home.profiles.Publish(staging, "bob"), core::NotFound);
    {
        std::ofstream(staging / "pash.db") << "not a vault";
    }
    CHECK_THROWS_AS((void)home.profiles.Publish(staging, "bob"), core::FormatError);

    std::filesystem::copy_file(home.profiles.DirectoryOf("alice") / "pash.db", staging / "pash.db",
                               std::filesystem::copy_options::overwrite_existing);
    {
        std::ofstream(staging / "pash.lock"); // this device's, never part of a vault
    }
    CHECK_THROWS_AS((void)home.profiles.Publish(staging, "bob"), core::InvalidOperation);
    std::filesystem::remove(staging / "pash.lock");
    CHECK_THROWS_AS((void)home.profiles.Publish(staging, "Alice"), core::AlreadyExists);
    CHECK(std::filesystem::is_directory(staging)); // refused: still there, for the caller to remove

    const ProfileEntry bob = home.profiles.Publish(staging, "bob");
    CHECK(bob.name == "bob");
    CHECK(bob.state == ProfileState::Ready);
    CHECK(bob.directory == home.profiles.DirectoryOf("bob"));
    CHECK_FALSE(std::filesystem::exists(staging));
    CHECK(Names(home.profiles.List()) == std::vector<std::string>{ "alice", "bob" });
}

TEST_CASE("RemoveDirectory removes read-only files, as git makes them")
{
    TestHome home;
    home.CreateProfile("alice", "password1");
    const std::filesystem::path objects = home.profiles.DirectoryOf("alice") / ".git" / "objects" / "ab";
    std::filesystem::create_directories(objects);
    {
        std::ofstream(objects / "cdef") << "object";
    }
    std::filesystem::permissions(objects / "cdef", std::filesystem::perms::owner_read,
                                 std::filesystem::perm_options::replace);
    home.profiles.RemoveDirectory("alice");
    CHECK_FALSE(std::filesystem::exists(home.profiles.DirectoryOf("alice")));
}
