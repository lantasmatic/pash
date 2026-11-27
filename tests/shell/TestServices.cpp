#include "ServicesImpl.h"

#include "ProfileStore.h"
#include "ShellTest.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <deque>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>

using namespace pash;
using namespace pash::shell;

namespace
{

ServicesImpl::InputReader Lines(std::deque<std::string> lines)
{
    return [lines = std::move(lines)](console::SecretSink& out) mutable {
        out.Clear();
        if (lines.empty())
        {
            return false;
        }
        out.Append(lines.front());
        lines.pop_front();
        return true;
    };
}

} // namespace

TEST_CASE("standard input is read a line at a time, or whole")
{
    ServicesImpl services;
    algo::SecureString text;
    console::SecretSinkFor sink(text);

    // No input at all: nothing to read.
    CHECK_FALSE(services.ReadInputLine(sink));
    services.ReadInput(sink, 100);
    CHECK(text.View().empty());

    services.SetInputReader(Lines({ "first", "", "third", "fourth" }));
    REQUIRE(services.ReadInputLine(sink));
    CHECK(text.View() == "first");
    services.ReadInput(sink, 100); // the rest, lines joined without a final line break
    CHECK(text.View() == "\nthird\nfourth");
    CHECK_FALSE(services.ReadInputLine(sink));
    CHECK(text.View().empty());
}

TEST_CASE("reading the whole input stops at the limit")
{
    ServicesImpl services;
    algo::SecureString text;
    console::SecretSinkFor sink(text);
    services.SetInputReader(Lines({ "12345", "678" }));
    CHECK_THROWS_WITH_AS(services.ReadInput(sink, 8), "the input is longer than 8 bytes", sdk::Error);
    CHECK(text.View().empty());

    services.SetInputReader(Lines({ "12345", "67" }));
    services.ReadInput(sink, 8);
    CHECK(text.View() == "12345\n67");
}

TEST_CASE("RunProcess hands the program to the spawner, in the foreground")
{
    ServicesImpl services;
    std::optional<platform::SpawnSpec> seen;
    services.SetSpawner([&](const platform::SpawnSpec& spec) {
        seen = spec;
        if (spec.output)
        {
            spec.output->Append("captured output");
        }
        platform::SpawnResult result;
        result.exitCode = 3;
        result.outputTruncated = true;
        result.interrupted = true;
        return result;
    });

    sdk::ProcessSpec spec;
    spec.argv = { "git", "status", "--porcelain" };
    spec.environment = { { "GIT_DIR", "/v/.git" } };
    spec.unsetEnvironment = { "GIT_INDEX_FILE" };
    spec.stdoutMode = sdk::ProcessStream::Capture;
    spec.stderrMode = sdk::ProcessStream::Null;
    spec.maxOutput = 99;
    const sdk::ProcessResult result = services.RunProcess(spec);

    REQUIRE(seen);
    CHECK(seen->argv == spec.argv);
    CHECK(seen->environment == spec.environment);
    CHECK(seen->unsetEnvironment == spec.unsetEnvironment);
    CHECK(seen->output != nullptr);
    CHECK(seen->stderrMode == platform::ChildStream::Null);
    CHECK(seen->maxOutput == 99);
    CHECK(seen->foreground);
    CHECK_FALSE(seen->input);
    CHECK(result.exitCode == 3);
    CHECK(result.output == "captured output");
    CHECK(result.outputTruncated);
    CHECK(result.interrupted);

    spec.stdoutMode = sdk::ProcessStream::Inherit;
    spec.stderrMode = sdk::ProcessStream::Inherit;
    (void)services.RunProcess(spec);
    CHECK(seen->output == nullptr);
    CHECK(seen->stdoutMode == platform::ChildStream::Inherit);
    CHECK(seen->stderrMode == platform::ChildStream::Inherit);
}

TEST_CASE("RunProcess refuses a relative path, and reports a program that cannot start")
{
    ServicesImpl services;
    bool spawned = false;
    services.SetSpawner([&](const platform::SpawnSpec&) -> platform::SpawnResult {
        spawned = true;
        throw core::IoError("cannot run 'nowhere'", std::make_error_code(std::errc::no_such_file_or_directory));
    });

    sdk::ProcessSpec spec;
    spec.argv = { "bin/git" };
    CHECK_THROWS_WITH_AS(services.RunProcess(spec), "cannot run 'bin/git': it is a relative path", sdk::Error);
    CHECK_FALSE(spawned);
    CHECK_FALSE(services.FindProgram("bin/git"));
    CHECK_FALSE(services.FindProgram("./git"));

    spec.argv = { "nowhere" };
    try
    {
        (void)services.RunProcess(spec);
        FAIL("no error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(e.Code() == sdk::ExitCode::Error);
        CHECK(std::string(e.what()).starts_with("cannot run 'nowhere'"));
    }
    CHECK(spawned);

    spec.stderrMode = sdk::ProcessStream::Capture;
    CHECK_THROWS_AS(services.RunProcess(spec), std::invalid_argument);
    CHECK_THROWS_AS(services.RunProcess({}), std::invalid_argument);
}

#ifdef PASH_PLATFORM_POSIX

TEST_CASE("RunProcess runs a real program")
{
    ServicesImpl services;
    REQUIRE(services.FindProgram("printf"));
    CHECK(services.FindProgram("printf")->is_absolute());
    CHECK_FALSE(services.FindProgram("pash-no-such-program-anywhere"));

    sdk::ProcessSpec spec;
    spec.argv = { "printf", "%s|", "a b", "$HOME" };
    spec.stdoutMode = sdk::ProcessStream::Capture;
    const sdk::ProcessResult result = services.RunProcess(spec);
    CHECK(result.exitCode == 0);
    CHECK(result.output == "a b|$HOME|");
    CHECK_FALSE(result.interrupted);
}

#endif // defined(PASH_PLATFORM_POSIX)

TEST_CASE("a draft profile is removed unless it is published")
{
    ServicesImpl services;
    CHECK_THROWS_AS((void)services.DraftProfile("bob"), sdk::Error); // no profile store

    test::TestHome home;
    home.CreateProfile("alice", "password1");
    services.SetProfiles(&home.profiles);
    CHECK_THROWS_AS((void)services.DraftProfile("Alice"), core::AlreadyExists);

    std::filesystem::path directory;
    {
        const std::unique_ptr<sdk::ProfileDraft> draft = services.DraftProfile("bob");
        CHECK(draft->Name() == "bob");
        directory = draft->Directory();
        const std::filesystem::path objects = directory / ".git" / "objects";
        std::filesystem::create_directories(objects);
        {
            std::ofstream(objects / "packed") << "read-only, as git makes it";
        }
        std::filesystem::permissions(objects / "packed", std::filesystem::perms::owner_read,
                                     std::filesystem::perm_options::replace);
    }
    CHECK_FALSE(std::filesystem::exists(directory));

    {
        const std::unique_ptr<sdk::ProfileDraft> draft = services.DraftProfile("bob");
        std::filesystem::copy_file(home.profiles.DirectoryOf("alice") / "pash.db", draft->Directory() / "pash.db");
        const sdk::ProfileInfo info = draft->Publish();
        CHECK(info.name == "bob");
        CHECK(info.directory == home.profiles.DirectoryOf("bob"));
        CHECK(info.vaultFile == home.profiles.DirectoryOf("bob") / "pash.db");
    }
    CHECK(home.profiles.Find("bob")); // destroying a published draft changes nothing
}
