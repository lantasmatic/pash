#include "BuildConfig.h"
#include "update/Package.h"
#include "update/Release.h"
#include "update/ReleaseNotes.h"

#include "core/TempDir.h"

#include <pash/console/Secret.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/sdk/Version.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>

using namespace pash::update;
namespace platform = pash::shell::platform;
namespace console = pash::console;

TEST_CASE("a missing or damaged updater can be replaced using only a verified staged helper")
{
    pash::tests::TempDir root;
    const auto stage = root / kWorkDirectory / "new";
    std::filesystem::create_directories(stage);
    const auto inventory = [](const std::string& digest) {
        return "pash-1.0.0-" PASH_UPDATE_TARGET "\n" + std::string(64, '0') + " " + kExecutable + "\n" + digest + " " +
               kUpdater + "\n";
    };
    WriteFile(root / kInventoryFile, inventory("a51a6c19a1ffc7416827e89adf20749d23ad42452c396cf7e627409f2896922c"));
    WriteFile(stage / kInventoryFile, inventory("8d906d61f92c9696387e566ecee255b733c79536074173a8eab915bad2d1fa28"));
    WriteFile(stage / kUpdater, "staged");
    SUBCASE("working installed helper")
    {
        WriteFile(root / kUpdater, "installed");
#ifdef PASH_PLATFORM_POSIX
        std::filesystem::permissions(root / kUpdater, std::filesystem::perms::owner_exec,
                                     std::filesystem::perm_options::add);
#endif
        CHECK(pash::tests::ReadFile(CopyUpdater(root.Path())) == "installed");
    }
    SUBCASE("missing")
    {
        CHECK(pash::tests::ReadFile(CopyUpdater(root.Path())) == "staged");
    }
    SUBCASE("modified")
    {
        WriteFile(root / kUpdater, "broken");
        CHECK(pash::tests::ReadFile(CopyUpdater(root.Path())) == "staged");
    }
    SUBCASE("unsafe")
    {
        std::filesystem::create_directory(root / kUpdater);
        CHECK_THROWS(CopyUpdater(root.Path()));
    }
    SUBCASE("corrupt staged copy")
    {
        WriteFile(stage / kUpdater, "broken");
        CHECK_THROWS(CopyUpdater(root.Path()));
    }
}

TEST_CASE("a finished Windows update is reported once and its running copy is cleaned up")
{
    pash::tests::TempDir root;
    const auto work = root / kWorkDirectory;
    std::filesystem::create_directory(work);
    WriteFile(work / kUpdater, "helper");
    WriteFile(root / kUpdater, "installed");
    std::string expected;
    SUBCASE("success from the previous updater")
    {
        WriteFile(work / kFinishedFile, "Successfully updated pash to " PASH_VERSION ".\n");
        expected = "Successfully updated pash to " PASH_VERSION ".\n\n";
    }
    SUBCASE("rollback with a control character in the error")
    {
        WriteFile(work / kFinishedFile, "Update failed: bad\x1b[31m file. Previous installation retained.\n");
        expected = "Update failed: bad^[[31m file. Previous installation retained.\n\n";
    }
    SUBCASE("recovery after the helper has already been removed")
    {
        std::filesystem::remove(work / kUpdater);
        WriteFile(work / kFinishedFile, "Restored previous pash installation.\n");
        expected = "Restored previous pash installation.\n\n";
    }
    std::ostringstream err;
    CleanupUpdate(root.Path(), err);
    CHECK_FALSE(std::filesystem::exists(work));
    CHECK(pash::tests::ReadFile(root / kUpdater) == "installed");
    CHECK(err.str() == expected);
    CleanupUpdate(root.Path(), err);
    CHECK(err.str() == expected);
}

TEST_CASE("startup leaves unfinished or unexpected update directories untouched")
{
    pash::tests::TempDir root;
    const auto work = root / kWorkDirectory;
    std::filesystem::create_directory(work);
    WriteFile(work / kUpdater, "helper");
    WriteFile(work / kFinishedFile, "Successfully updated pash to " PASH_VERSION ".\n");
    SUBCASE("active")
    {
        std::filesystem::remove(work / kFinishedFile);
    }
    SUBCASE("interrupted")
    {
        WriteFile(work / "journal", "pending");
    }
    SUBCASE("unrelated files")
    {
        WriteFile(work / "keep", "unrelated");
    }
    SUBCASE("incomplete marker")
    {
        WriteFile(work / kFinishedFile, "Successfully updated pash to ");
    }
    SUBCASE("unexpected result")
    {
        WriteFile(work / kFinishedFile, "unknown\n");
    }
    std::ostringstream err;
    CleanupUpdate(root.Path(), err);
    CHECK(err.str().empty());
    CHECK(pash::tests::ReadFile(work / kUpdater) == "helper");
}

TEST_CASE("release notes render GitHub headings, bullets and changelog links with or without color")
{
    constexpr std::string_view notes =
        "\n## What's Changed\n"
        "* Add auto-update feature by @lantasmatic in https://github.com/lantasmatic/pash/pull/16\n\n\n"
        "**Full Changelog**: https://github.com/lantasmatic/pash/compare/v1.2.2...v1.3.1\n";
    std::ostringstream plain;
    RenderReleaseNotes(plain, notes);
    CHECK(plain.str() ==
          "What's Changed\n"
          "  • Add auto-update feature by @lantasmatic in https://github.com/lantasmatic/pash/pull/16\n\n"
          "Full Changelog: https://github.com/lantasmatic/pash/compare/v1.2.2...v1.3.1");

    std::ostringstream styled;
    constexpr auto depth = console::ColorDepth::Basic;
    console::EnableColor(styled, depth);
    RenderReleaseNotes(styled, notes);
    CHECK(console::StripEscapes(styled.str()) == plain.str());
    CHECK(styled.str().starts_with(console::Paint("What's Changed", console::styles::Selected, depth)));
    CHECK(styled.str().find(console::Paint("Full Changelog", console::styles::Strong, depth)) != std::string::npos);
    const std::string url = console::Paint("https://github.com/lantasmatic/pash/pull/16", console::styles::Link, depth);
    CHECK(styled.str().find(url) != std::string::npos);
}

TEST_CASE("release notes recognize bare URLs alongside Markdown without styling punctuation")
{
    std::ostringstream out;
    constexpr auto depth = console::ColorDepth::Basic;
    console::EnableColor(out, depth);
    RenderReleaseNotes(out, "**See** (HTTPS://example.org/a(b)), [more](https://two.org) and http://three.org.");
    CHECK(out.str().find("(" + console::Paint("HTTPS://example.org/a(b)", console::styles::Link, depth) + "),") !=
          std::string::npos);
    CHECK(out.str().ends_with(console::Paint("http://three.org", console::styles::Link, depth) + "."));
}

TEST_CASE("release notes keep inline code literal and link destinations visible")
{
    std::ostringstream out;
    RenderReleaseNotes(out, "# 更新\n- Try **pash** `cat **name**`\n+ See [docs](https://example.org)\n"
                            " \t\n\n###### More\nhttp://example.org");
    CHECK(out.str() ==
          "更新\n  • Try pash cat **name**\n  • See docs (https://example.org)\n\nMore\nhttp://example.org");
}

TEST_CASE("release notes leave unmatched markers alone and escape controls inside Markdown")
{
    std::ostringstream out;
    RenderReleaseNotes(out, "####### Too deep\n**unclosed\n`unfinished\n[broken](url\n"
                            "**bad\x1b[31m** [link](https://example.org/\x07)");
    CHECK(out.str() ==
          "####### Too deep\n**unclosed\n`unfinished\n[broken](url\nbad^[[31m link (https://example.org/^G)");

    std::ostringstream empty;
    RenderReleaseNotes(empty, " \n\t\n");
    CHECK(empty.str() == "No release notes provided.");
}

TEST_CASE("stable releases compare numerically and reject malformed tags")
{
    CHECK(ParseVersion("1.10.0") > ParseVersion("1.9.99"));
    CHECK(ParseVersion("2.0.0") > ParseVersion("1.99.1"));
    for (const std::string_view bad :
         { "", "1.0", "1..2", "1.2.3-rc1", "0.1.2.3", "01.2.3", "-1.0.0", "999999999999.0.0" })
    {
        CHECK_THROWS(ParseVersion(bad));
    }
    CHECK_THROWS(ParseRelease("{"));
    CHECK_THROWS(ParseRelease(R"({"draft":false,"prerelease":true,"tag_name":"v2.0.0","assets":[]})"));
    CHECK_THROWS(ParseRelease(R"({"draft":true,"prerelease":false,"tag_name":"v2.0.0","assets":[]})"));
    const Release release = ParseRelease(
        R"({"draft":false,"prerelease":false,"tag_name":"v2.0.0","assets":[{"name":"package"}],"body":null})");
    CHECK(release.notes.empty());
    CHECK(release.assets.contains("package"));
}

TEST_CASE("update fails closed on network or signature errors")
{
    for (int code : { 6, 22, 28 })
    {
        CHECK_THROWS(Latest([&](const platform::SpawnSpec&) { return platform::SpawnResult{ code }; }));
    }
    int calls = 0;
    const Release release{ "2.0.0",
                           "",
                           { "pash-update.json", "pash-update.sig",
                             std::string("pash-2.0.0-" PASH_UPDATE_TARGET) + kArchiveExtension } };
    const auto spawn = [&](const platform::SpawnSpec& spec) {
        ++calls;
        spec.output->Append(std::string(64, 'x'));
        return platform::SpawnResult{ 0 };
    };
    CHECK_THROWS_WITH(Stage(release, {}, spawn, std::string(64, 'a')), "release signature verification failed");
    CHECK(calls == 2);
}

TEST_CASE("updater only manages package paths")
{
    for (const std::string_view name : { "../pash", "/pash", "vault/test", "pash.conf", "plugins/../evil.dll",
                                         "plugins/a\\b.dll", "plugins/.hidden.so", "plugins/test.so:stream" })
    {
        CHECK_FALSE(IsPackageFile(name));
    }
    CHECK(IsPackageFile("plugins/git.so"));
    CHECK(IsPackageFile(kExecutable));
    CHECK(IsPackageFile(kUpdater));
}
