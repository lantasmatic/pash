#include "ShellTest.h"

#include "CommandRegistry.h"
#include "Completer.h"
#include "SessionImpl.h"
#include "Tokenizer.h"

#include "console/FakeTerminal.h"

#include <pash/sdk/Command.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;

namespace
{

/**
 * @brief A command that only declares arguments: completion never runs commands.
 */
class SpecCommand final : public sdk::Command
{
public:
    SpecCommand(std::string name, std::uint32_t flags, std::function<void(sdk::ArgSpec&)> define,
                std::vector<std::string> aliases = {})
        : _info{ .name = std::move(name),
                 .summary = "test",
                 .category = "Testing",
                 .aliases = std::move(aliases),
                 .access = sdk::Access::None,
                 .flags = flags },
          _define(std::move(define))
    {
    }

    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        if (_define)
        {
            _define(spec);
        }
    }

    sdk::ExitCode Run(sdk::Context&, const sdk::Arguments&) const override
    {
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info;
    std::function<void(sdk::ArgSpec&)> _define;
};

/// Like `-u alice`: the fixture also has a profile bob, for profile completion.
SessionSettings AliceSettings()
{
    SessionSettings settings;
    settings.user = "alice";
    return settings;
}

struct Fixture
{
    Fixture()
        : fake({ 40, 10 }, false, false), chain(fake.console, kShortLockTimeout),
          session(home.profiles, chain, AliceSettings()), completer(registry, session, home.profiles)
    {
        AddScripted(chain, { "password1" }, true);
        home.CreateProfile("alice", "password1", [](core::Vault& v) {
            v.CreateEntry(P("/work/github"));
            v.SetField(P("/work/github"), "user", "tony");
            v.SetField(P("/work/github"), "password", "x");
            v.CreateEntry(P("/work/gitlab"));
            v.CreateEntry(P("/work/my entry"));
            v.CreateGroup(P("/work/old"));
            v.CreateGroup(P("/home"));
        });
        home.profiles.CreateDirectory("bob");

        Add("cat", sdk::CommandFlag::EntryScoped, [](sdk::ArgSpec& spec) {
            spec.Positional("entry", "Entry").Kind(sdk::ValueKind::Entry);
            spec.Positional("fields", "Fields").Kind(sdk::ValueKind::Field).Many();
            spec.Flag("show", "-s,--show", "Show");
            spec.Option("format", "-f,--format", "Format").Choice({ "table", "json" });
        });
        Add("cd", sdk::CommandFlag::ReplOnly,
            [](sdk::ArgSpec& spec) { spec.Positional("group", "Group").Kind(sdk::ValueKind::Group); });
        Add("tree", 0, [](sdk::ArgSpec& spec) { spec.Positional("path", "Path").Kind(sdk::ValueKind::Path); });
        Add("use", 0, [](sdk::ArgSpec& spec) { spec.Positional("name", "Profile").Kind(sdk::ValueKind::Profile); });
        Add("help", sdk::CommandFlag::EntryScoped,
            [](sdk::ArgSpec& spec) { spec.Positional("command", "Command").Kind(sdk::ValueKind::Command); });
        Add("import", 0, [](sdk::ArgSpec& spec) { spec.Positional("file", "File").Kind(sdk::ValueKind::File); });
        Add("git", 0, [](sdk::ArgSpec& spec) { spec.Rest("args", "Arguments"); });
        Add("field", sdk::CommandFlag::EntryScoped, [](sdk::ArgSpec& spec) {
            // A spec with subcommands has no positionals of its own.
            sdk::ArgSpec& rename = spec.Subcommand("rename", "Rename a field");
            rename.Positional("entry", "Entry").Kind(sdk::ValueKind::Entry);
            rename.Positional("old", "Field").Kind(sdk::ValueKind::Field).Required();
            spec.Subcommand("remove", "Remove a field");
        });
        Add("conf", 0,
            [](sdk::ArgSpec& spec) { spec.Positional("key", "Key").Choice({ "auto-lock", "color" }).HideChoices(); });
        Add("secret", sdk::CommandFlag::Hidden, {});
        Add("list", 0, {}, { "l" });
    }

    void Add(std::string name, std::uint32_t flags, std::function<void(sdk::ArgSpec&)> define,
             std::vector<std::string> aliases = {})
    {
        commands.push_back(
            std::make_unique<SpecCommand>(std::move(name), flags, std::move(define), std::move(aliases)));
        REQUIRE(registry.Add(*commands.back(), "tests", 0, false).added);
    }

    void Unlock()
    {
        (void)session.Ensure(sdk::Access::Read, 0);
    }

    /// The candidate texts for a line with the cursor at its end.
    std::vector<std::string> Texts(std::string_view line, DispatchMode mode = DispatchMode::Repl()) const
    {
        std::vector<std::string> texts;
        for (const auto& candidate : completer.Complete(line, line.size(), mode).candidates)
        {
            texts.push_back(candidate.text);
        }
        return texts;
    }

    TestHome home;
    FakeConsole fake;
    UnlockChain chain;
    SessionImpl session;
    CommandRegistry registry;
    std::vector<std::unique_ptr<SpecCommand>> commands;
    Completer completer;
};

using Texts = std::vector<std::string>;

} // namespace

TEST_CASE("the first word completes to commands and aliases offered here")
{
    Fixture f;
    CHECK(f.Texts("c") == Texts{ "cat", "cd", "conf" });
    CHECK(f.Texts("l") == Texts{ "l", "list" });
    CHECK(f.Texts("sec").empty()); // hidden
    CHECK(f.Texts("").size() == 11);
    // Inside a nested shell only its commands are offered.
    CHECK(f.Texts("", DispatchMode::Nested(sdk::CommandFlag::EntryScoped)) == Texts{ "cat", "field", "help" });

    const console::Completion completion = f.completer.Complete("ca", 2, DispatchMode::Repl());
    CHECK(completion.start == 0);
    CHECK(completion.end == 2);
    CHECK(completion.appendSpace);
}

TEST_CASE("switches complete from the spec, with --help")
{
    Fixture f;
    CHECK(f.Texts("cat --") == Texts{ "--format", "--help", "--show" });
    CHECK(f.Texts("cat -") == Texts{ "--format", "--help", "--show", "-f", "-s" });
    CHECK(f.Texts("cat --s") == Texts{ "--show" });
    CHECK(f.Texts("nope --").empty());
}

TEST_CASE("an option's value completes from its choices")
{
    Fixture f;
    CHECK(f.Texts("cat --format ") == Texts{ "json", "table" });
    CHECK(f.Texts("conf a") == Texts{ "auto-lock" }); // hidden from help, but still completed
    CHECK(f.Texts("cat -f j") == Texts{ "json" });
    // After the value, positionals again.
    f.Unlock();
    CHECK(f.Texts("cat -f json /work/gith") == Texts{ "/work/github" });
}

TEST_CASE("a setting completes to pash's keys and to the settings commands declare")
{
    Fixture f;
    f.Add("settings", 0, [](sdk::ArgSpec& spec) {
        spec.Positional("key", "Key").Kind(sdk::ValueKind::Setting);
        spec.Setting("tests.colour", "A colour", "red");
        spec.Setting("tests.size", "A size");
    });
    CHECK(f.Texts("settings au") == Texts{ "auto-lock" });
    CHECK(f.Texts("settings a") == Texts{ "allow-user-plugins", "auto-lock" });
    CHECK(f.Texts("settings tests.") == Texts{ "tests.colour", "tests.size" });
}

TEST_CASE("vault paths complete only while the vault is unlocked")
{
    Fixture f;
    CHECK(f.Texts("cat /wo").empty());
    f.Unlock();
    CHECK(f.Texts("cat /wo") == Texts{ "/work/" });
    CHECK(f.Texts("cat /work/") == Texts{ "/work/github", "/work/gitlab", "/work/my\\ entry", "/work/old/" });
    CHECK(f.Texts("cat /work/git") == Texts{ "/work/github", "/work/gitlab" });
    // Groups only where a group is wanted; groups and entries for a path.
    CHECK(f.Texts("cd /work/") == Texts{ "/work/old/" });
    CHECK(f.Texts("tree /") == Texts{ "/home/", "/work/" });
    // Relative to the current group, and through `..`.
    f.session.SetCwd(P("/work"));
    CHECK(f.Texts("cat gi") == Texts{ "github", "gitlab" });
    CHECK(f.Texts("cd ../h") == Texts{ "../home/" });
    CHECK(f.Texts("cat /nowhere/x").empty());
}

TEST_CASE("a unique group gets no space after it, so the next segment can follow")
{
    Fixture f;
    f.Unlock();
    const console::Completion group = f.completer.Complete("cd /wo", 6, DispatchMode::Repl());
    REQUIRE(group.candidates.size() == 1);
    CHECK_FALSE(group.appendSpace);
    CHECK(group.candidates[0].display == "work/");

    const console::Completion entry = f.completer.Complete("cat /work/githu", 15, DispatchMode::Repl());
    REQUIRE(entry.candidates.size() == 1);
    CHECK(entry.appendSpace);
}

TEST_CASE("a quoted word is replaced whole, with the quoting the tokenizer reads back")
{
    Fixture f;
    f.Unlock();
    const std::string line = "cat '/work/my e";
    const console::Completion completion = f.completer.Complete(line, line.size(), DispatchMode::Repl());
    REQUIRE(completion.candidates.size() == 1);
    CHECK(completion.start == 4); // the opening quote is replaced too
    CHECK(completion.candidates[0].text == "/work/my\\ entry");
}

TEST_CASE("fields complete from the entry named before them, or the scope")
{
    Fixture f;
    f.Unlock();
    CHECK(f.Texts("cat /work/github ") == Texts{ "password", "user" });
    CHECK(f.Texts("cat /work/github us") == Texts{ "user" });
    CHECK(f.Texts("cat /work/github user p") == Texts{ "password" });

    // In a scope the optional entry is the scope's, so the first value is already a field.
    f.session.SetScope(P("/work/github"));
    CHECK(f.Texts("cat ", DispatchMode::Nested(sdk::CommandFlag::EntryScoped)) == Texts{ "password", "user" });

    // $N stands for its result.
    f.session.SetScope(std::nullopt);
    f.session.SetPathResults({ P("/work/github") });
    CHECK(f.Texts("cat $0 u") == Texts{ "user" });
}

TEST_CASE("$ completes variable names, and earlier words expand them")
{
    Fixture f;
    f.Unlock();
    f.session.SetVariable("gh", "/work/github");
    f.session.SetVariable("gl", "/work/gitlab");
    f.session.SetVariable("home", "/home");
    CHECK(f.Texts("cat $g") == Texts{ "$gh", "$gl" });
    CHECK(f.Texts("cat $") == Texts{ "$gh", "$gl", "$home" });
    CHECK(f.Texts("cat $h") == Texts{ "$home" });
    CHECK(f.Texts("$g").empty());      // never the command name
    CHECK(f.Texts("cat '$g").empty()); // quoted: a literal $, so a vault path, and there is none

    const console::Completion completion = f.completer.Complete("cat $h", 6, DispatchMode::Repl());
    REQUIRE(completion.candidates.size() == 1);
    CHECK(completion.start == 4);
    CHECK(completion.candidates[0].text == "$home"); // never quoted to \$home

    // The entry named by a variable gives the fields to complete.
    CHECK(f.Texts("cat $gh ") == Texts{ "password", "user" });
    CHECK(f.Texts("cat \"$gh\" u") == Texts{ "user" });
}

TEST_CASE("subcommands complete, then their own arguments")
{
    Fixture f;
    f.Unlock();
    CHECK(f.Texts("field ") == Texts{ "remove", "rename" });
    CHECK(f.Texts("field re") == Texts{ "remove", "rename" });
    CHECK(f.Texts("field ren") == Texts{ "rename" });
    f.session.SetScope(P("/work/github"));
    CHECK(f.Texts("field rename ") == Texts{ "password", "user" });
}

TEST_CASE("profiles, commands and files complete by kind")
{
    Fixture f;
    CHECK(f.Texts("use ") == Texts{ "alice", "bob" });
    CHECK(f.Texts("help c") == Texts{ "cat", "cd", "conf" });

    std::ofstream(f.home.dir / "dump.xml") << "x";
    std::filesystem::create_directory(f.home.dir / "sub");
    std::ofstream(f.home.dir / ".hidden") << "x";
    // '/' separates on every platform; a native Windows path would need its backslashes escaped.
    const std::string base = f.home.dir.Path().generic_string() + "/";
    CHECK(f.Texts("import " + base + "d") == Texts{ base + "dump.xml" });
    CHECK(f.Texts("import " + base + "s") == Texts{ base + "sub/" });
    const Texts all = f.Texts("import " + base);
    CHECK(std::find(all.begin(), all.end(), base + ".hidden") == all.end());
    CHECK(f.Texts("import " + base + ".h") == Texts{ base + ".hidden" });

#ifdef PASH_PLATFORM_WINDOWS
    // A native path, quoted or with its backslashes escaped, completes too, and comes back escaped.
    const std::string native = f.home.dir.Path().string() + "\\";
    CHECK(f.Texts("import '" + native + "d") == Texts{ QuoteWord(native + "dump.xml") });
    CHECK(f.Texts("import " + QuoteWord(native + "s")) == Texts{ QuoteWord(native + "sub/") });
#endif
}

TEST_CASE("the rest of a pass-through command is left alone")
{
    Fixture f;
    CHECK(f.Texts("git ").empty());
    CHECK(f.Texts("git commit -").empty());
}
