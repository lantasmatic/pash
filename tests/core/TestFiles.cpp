#include "TempDir.h"

#include <pash/core/Error.h>
#include <pash/core/Files.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace pash;
using tests::Bytes;
using tests::Text;

TEST_CASE("files are written atomically and read back")
{
    const tests::TempDir dir;
    const auto file = dir / "data.bin";

    core::WriteFileAtomically(file, Bytes("hello"));
    CHECK(Text(core::ReadFile(file, 1024)) == "hello");
    core::WriteFileAtomically(file, Bytes("a longer replacement"));
    CHECK(Text(core::ReadFile(file, 1024)) == "a longer replacement");
    core::WriteFileAtomically(file, {});
    CHECK(core::ReadFile(file, 1024).empty());

    CHECK(dir.List() == std::vector<std::string>{ "data.bin" }); // no temporary file left behind
#ifdef PASH_PLATFORM_POSIX
    const auto permissions = std::filesystem::status(file).permissions() & std::filesystem::perms::all;
    CHECK(permissions == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
}

TEST_CASE("reading refuses what it should")
{
    const tests::TempDir dir;
    const auto file = dir / "data.bin";
    core::WriteFileAtomically(file, Bytes("0123456789"));

    CHECK(core::ReadFile(file, 10).size() == 10);
    CHECK_THROWS_AS((void)core::ReadFile(file, 9), core::IoError);
    CHECK_THROWS_AS((void)core::ReadFile(dir / "missing", 10), core::NotFound);
    CHECK_THROWS_AS((void)core::ReadFile(dir.Path(), 10), core::IoError);
}

TEST_CASE("a failed write leaves the target untouched")
{
    const tests::TempDir dir;

    SUBCASE("the directory does not exist")
    {
        CHECK_THROWS_AS(core::WriteFileAtomically(dir / "missing" / "file", Bytes("x")), core::IoError);
        CHECK(dir.List().empty());
    }
    SUBCASE("the target is a directory")
    {
        const auto target = dir / "target";
        std::filesystem::create_directory(target);
        core::WriteFileAtomically(target / "inside", Bytes("kept"));
        CHECK_THROWS_AS(core::WriteFileAtomically(target, Bytes("x")), core::IoError);
        CHECK(std::filesystem::is_directory(target));
        CHECK(Text(core::ReadFile(target / "inside", 16)) == "kept");
        CHECK(dir.List() == std::vector<std::string>{ "target" }); // the temporary file was removed
    }
#ifdef PASH_PLATFORM_POSIX
    SUBCASE("the directory is read-only")
    {
        const auto file = dir / "file";
        core::WriteFileAtomically(file, Bytes("old"));
        std::filesystem::permissions(dir.Path(),
                                     std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
        // Root ignores directory permissions; only check when the write is really refused.
        bool refused = false;
        try
        {
            core::WriteFileAtomically(file, Bytes("new"));
        }
        catch (const core::IoError& e)
        {
            refused = true;
            CHECK(e.Code() == std::errc::permission_denied);
        }
        std::filesystem::permissions(dir.Path(), std::filesystem::perms::owner_all);
        if (refused)
        {
            CHECK(Text(core::ReadFile(file, 16)) == "old");
        }
    }
#endif
}
