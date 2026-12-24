// The git plugin against real git: a bare repository in a temporary directory is the remote, and two fixtures are two
// devices. Every call of git is isolated from the user's configuration (Programs). Without git, the cases pass
// without checking anything.

#include "CommandTest.h"

#include "console/FakeTerminal.h"
#include "core/TempDir.h"

#include <pash/core/Files.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef PASH_PLATFORM_POSIX
#include <sys/stat.h>
#endif

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

namespace
{

bool HaveGit()
{
    static const bool found = platform::FindProgram("git").has_value();
    return found;
}

#define SKIP_WITHOUT_GIT()                                                                                             \
    if (!HaveGit())                                                                                                    \
    {                                                                                                                  \
        MESSAGE("git is not installed: nothing checked");                                                              \
        return;                                                                                                        \
    }

std::filesystem::path Dir(const CommandFixture& f, std::string_view profile = "alice")
{
    return f.home.dir / "vault" / std::string(profile);
}

/// What is in a data home's vault/ directory, hidden drafts included.
std::vector<std::string> VaultRootEntries(const CommandFixture& f)
{
    std::vector<std::string> names;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(f.home.dir / "vault", error))
    {
        names.push_back(entry.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

/**
 * @brief The test's own git, isolated like the plugin's, with an identity for the commits it makes.
 */
std::string Git(const std::filesystem::path& config, std::vector<std::string> args, int expect = 0)
{
    platform::SpawnSpec spec;
    spec.argv = { "git", "-c", "user.name=Test", "-c", "user.email=test@example.com" };
    spec.argv.insert(spec.argv.end(), args.begin(), args.end());
    Programs::Isolate(spec, config);
    console::test::StringSecret out;
    spec.output = &out;
    spec.stderrMode = platform::ChildStream::Null;
    const platform::SpawnResult result = platform::Spawn(spec);
    CHECK_MESSAGE(result.exitCode == expect, "git " << args.front());
    std::string text = out.value;
    while (!text.empty() && text.back() == '\n')
    {
        text.pop_back();
    }
    return text;
}

/// The email of this device's commits, as the plugin makes it: pash@, then the host name up to its first dot.
std::string DeviceEmail()
{
    std::string device = platform::HostName();
    device = device.substr(0, device.find('.'));
    for (char& c : device)
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                           c == '_' || c == '.';
        c = plain ? c : '-';
    }
    return "pash@" + (device.empty() ? std::string("localhost") : device);
}

/// git in a device's repository.
std::string In(const CommandFixture& f, std::vector<std::string> args, int expect = 0)
{
    args.insert(args.begin(), { "-C", Dir(f).string() });
    return Git(f.programs.gitConfig, std::move(args), expect);
}

/**
 * @brief A bare repository to share vaults on. Its HEAD names `master`, as `git init --bare` makes it without
 * configuration, while pash pushes `main`.
 */
struct Remote
{
    tests::TempDir dir;
    std::filesystem::path path = dir / "remote.git";

    Remote()
    {
        if (HaveGit())
        {
            Git(dir / "gitconfig", { "init", "-q", "--bare", path.string() });
        }
    }

    std::string Subjects() const
    {
        return Git(dir / "gitconfig", { "--git-dir", path.string(), "log", "--format=%s", "main" });
    }
};

/// A second device: the remote's vault cloned as alice into an empty data home.
void CloneInto(CommandFixture& device, const Remote& remote)
{
    REQUIRE(device.Run({ "git", "clone", remote.path.string(), "alice" }) == sdk::ExitCode::Ok);
    device.ClearOutput();
}

/// The first device: alice's vault, shared on the remote.
void Share(CommandFixture& f, const Remote& remote)
{
    REQUIRE(f.Run({ "git", "init", remote.path.string() }) == sdk::ExitCode::Ok);
    REQUIRE(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
}

bool Has(const core::Vault& vault, std::string_view path)
{
    return vault.Find(P(path)) != nullptr;
}

/// No terminal: nothing asks, and git is told not to.
CommandOptions NoTerminal()
{
    CommandOptions options;
    options.terminal = false;
    return options;
}

/// Another device, with an empty data home, where choosing a side is confirmed already (--yes).
CommandOptions SecondDevice()
{
    CommandOptions options = NoTerminal();
    options.globalOptions = { "--yes" };
    options.createProfile = false;
    return options;
}

} // namespace

TEST_CASE("git init commits the vault, with pash's files and nothing else")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    {
        std::ofstream(Dir(f) / "notes.txt") << "not for git\n";
    }
    CHECK(f.Run({ "git", "init" }) == sdk::ExitCode::Ok);
    CHECK(f.Err().find("profile 'alice' is a git repository now, with the vault committed") != std::string::npos);
    CHECK(f.Err().find("commit later changes with: git commit; or share them on a remote: git remote URL, then git "
                       "sync") != std::string::npos);

    CHECK(In(f, { "ls-files" }) == ".gitattributes\n.gitignore\npash.db");
    CHECK(In(f, { "symbolic-ref", "--short", "HEAD" }) == "main");
    CHECK(In(f, { "log", "--format=%an <%ae>|%s" }) == "alice <" + DeviceEmail() + ">|Add the vault");
    (void)In(f, { "config", "--get", "core.worktree" }, 1); // git records no path
    // Whatever a remote's .gitattributes says, nothing filters or converts the vault.
    CHECK(In(f, { "check-attr", "filter", "text", "--", "pash.db" }) == "pash.db: filter: unset\npash.db: text: unset");

    f.ClearOutput();
    CHECK(f.Run({ "git", "init" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("profile 'alice' is a git repository already") != std::string::npos);
}

TEST_CASE("git init checks the remote's URL first, and makes a local path absolute")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    CHECK(f.Run({ "git", "init", "--", "-oProxyCommand=x" }) == sdk::ExitCode::Usage);
    CHECK(f.Err().find("a URL cannot start with '-'") != std::string::npos);
    CHECK(f.Run({ "git", "init", "ext::sh -c touch% /tmp/pwned" }) == sdk::ExitCode::Usage);
    CHECK(f.Err().find("the ext:: and fd:: transports run commands") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(Dir(f) / ".git")); // nothing was done

    CHECK(f.Run({ "git", "init", "relative/remote.git" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "remote" }) == sdk::ExitCode::Ok);
    const std::filesystem::path shown(f.Out().substr(0, f.Out().size() - 1));
    CHECK(shown.is_absolute());
    CHECK(shown == (std::filesystem::current_path() / "relative" / "remote.git").lexically_normal());
}

TEST_CASE("the git subcommands need a repository of the profile's own")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    for (const std::vector<std::string>& line : std::vector<std::vector<std::string>>{
             { "git", "status" }, { "git", "log" }, { "git", "remote" }, { "git", "commit" }, { "git", "sync" } })
    {
        f.ClearOutput();
        CHECK(f.Run(line) == sdk::ExitCode::Error);
        CHECK(f.Err().find("profile 'alice' is not a git repository") != std::string::npos);
        CHECK(f.Err().find("hint: make it one with: git init [URL]") != std::string::npos);
    }

    // A `.git` file points at a repository elsewhere: never used.
    {
        std::ofstream(Dir(f) / ".git") << "gitdir: /elsewhere\n";
    }
    f.ClearOutput();
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("is not a directory: pash uses only a repository of its own") != std::string::npos);
    CHECK(f.Run({ "git", "init" }) == sdk::ExitCode::Error);
}

TEST_CASE("git never finds a repository around the profile")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    Git(f.programs.gitConfig, { "init", "-q", f.home.dir.Path().string() }); // the data home is in a repository
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("profile 'alice' is not a git repository") != std::string::npos);

    // The profile becomes a repository of its own; the one around it gets nothing.
    CHECK(f.Run({ "git", "init" }) == sdk::ExitCode::Ok);
    CHECK(In(f, { "log", "--format=%s" }) == "Add the vault");
    (void)Git(f.programs.gitConfig, { "-C", f.home.dir.Path().string(), "rev-parse", "--verify", "-q", "HEAD" }, 1);
}

TEST_CASE("git sync shares the vault, commits what changed and pushes it")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture f(FillVault, NoTerminal());
    REQUIRE(f.Run({ "git", "init", remote.path.string() }) == sdk::ExitCode::Ok);
    f.ClearOutput();

    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: shared the vault on origin/main\n");
    CHECK(In(f, { "rev-parse", "--abbrev-ref", "main@{upstream}" }) == "origin/main");
    f.ClearOutput();
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: up to date with origin/main\n");

    REQUIRE(f.Run({ "touch", "/work/secret-project" }) == sdk::ExitCode::Ok);
    {
        std::ofstream(Dir(f) / "scratch.txt") << "stays here\n"; // not pash's: never committed
    }
    f.ClearOutput();
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: committed the changes to the vault\npash: pushed 1 commit to origin/main\n");

    REQUIRE(f.Run({ "rm", "-f", "/work/secret-project" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "git", "sync", "-m", "Rotate the keys" }) == sdk::ExitCode::Ok);

    // The remote learns nothing about the entries from the messages.
    CHECK(remote.Subjects() == "Rotate the keys\nUpdate the vault\nAdd the vault");
    CHECK(In(f, { "ls-files" }) == ".gitattributes\n.gitignore\npash.db");
}

TEST_CASE("commits are made by the profile on this device, whatever git's configuration says, and run no hook")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture f(FillVault, NoTerminal());
    {
        std::ofstream(f.programs.gitConfig) << "[user]\n\tname = Alice\n\temail = alice@example.com\n";
    }
    Share(f, remote);
#ifdef PASH_PLATFORM_POSIX
    const std::filesystem::path hook = Dir(f) / ".git" / "hooks" / "pre-commit";
    std::filesystem::create_directories(hook.parent_path());
    {
        std::ofstream(hook) << "#!/bin/sh\nexit 1\n";
    }
    REQUIRE(chmod(hook.c_str(), 0700) == 0);
#endif
    REQUIRE(f.Run({ "touch", "/new" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    const std::string identity = "alice <" + DeviceEmail() + ">";
    CHECK(In(f, { "log", "--format=%an <%ae>|%cn <%ce>" }) ==
          identity + "|" + identity + "\n" + identity + "|" + identity);
}

TEST_CASE("git commit commits the vault's changes, without a remote")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    REQUIRE(f.Run({ "git", "init" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "commit" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: nothing to commit: the vault is as it was committed\n");

    REQUIRE(f.Run({ "touch", "/work/new" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "commit" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: committed the changes to the vault\n");
    REQUIRE(f.Run({ "rm", "-f", "/work/new" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "git", "commit", "-m", "Tidy up" }) == sdk::ExitCode::Ok);
    CHECK(In(f, { "log", "--format=%s" }) == "Tidy up\nUpdate the vault\nAdd the vault");
    CHECK(In(f, { "status", "--porcelain" }).empty());

    // A repository's files that went missing come back with the next commit.
    std::filesystem::remove(Dir(f) / ".gitignore");
    CHECK(f.Run({ "git", "commit" }) == sdk::ExitCode::Ok);
    CHECK(In(f, { "status", "--porcelain" }).empty());
    CHECK(std::filesystem::exists(Dir(f) / ".gitignore"));
}

TEST_CASE("git sync needs a remote, a branch and no unfinished git work")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    REQUIRE(f.Run({ "git", "init" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("profile 'alice' has no remote to sync with") != std::string::npos);
    CHECK(f.Err().find("hint: set one with: git remote URL; or commit without one: git commit") != std::string::npos);

    Remote remote;
    REQUIRE(f.Run({ "git", "remote", remote.path.string() }) == sdk::ExitCode::Ok);
    In(f, { "checkout", "-q", "--detach" });
    f.ClearOutput();
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("is on no branch") != std::string::npos);
    In(f, { "checkout", "-q", "main" });

    {
        std::ofstream(Dir(f) / ".git" / "MERGE_HEAD") << In(f, { "rev-parse", "HEAD" }) << '\n';
    }
    f.ClearOutput();
    CHECK(f.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("a merge started with git itself is not finished") != std::string::npos);
    f.ClearOutput();
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("unfinished  a merge, started with git itself") != std::string::npos);
}

TEST_CASE("a second device pulls what the first pushed, and the shell reloads it")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    REQUIRE(b.Repl("ls /work") == sdk::ExitCode::Ok); // unlocked from here on

    REQUIRE(a.Run({ "touch", "/work/added-on-a" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);

    b.ClearOutput();
    CHECK(b.Repl("git sync") == sdk::ExitCode::Ok);
    CHECK(b.Err() == "pash: pulled 1 commit from origin/main; the vault changed\n");
    CHECK(std::filesystem::exists(Dir(b) / "pash.db.bak")); // the version before the pull
    b.ClearOutput();
    CHECK(b.Repl("ls /work") == sdk::ExitCode::Ok);
    CHECK(b.Err().find("the vault changed on disk and was reloaded") != std::string::npos);
    CHECK(b.Out().find("added-on-a") != std::string::npos);
    CHECK(Has(b.OnDisk(), "/work/added-on-a"));
}

TEST_CASE("when both devices changed the vault, git sync stops and says how to go on")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);

    REQUIRE(a.Run({ "touch", "/from-a" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "touch", "/from-b" }) == sdk::ExitCode::Ok);

    b.ClearOutput();
    CHECK(b.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("the vault changed both here and on origin/main since the last sync") != std::string::npos);
    CHECK(b.Err().find("hint: merge the two with: git merge; or keep one side with: git sync --keep-local") !=
          std::string::npos);
    CHECK(Has(b.OnDisk(), "/from-b")); // nothing was lost: committed, not pushed
    CHECK_FALSE(Has(b.OnDisk(), "/from-a"));

    b.ClearOutput();
    CHECK(b.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(b.Out().find("1 commit to push and 1 to pull (as of the last fetch): git merge brings them together") !=
          std::string::npos);

    // Choosing a side cannot be undone in the vault, so it is confirmed: here there is no terminal and no --yes.
    CHECK(a.Run({ "git", "sync", "--take-remote" }) == sdk::ExitCode::NeedsInteraction);
}

TEST_CASE("git sync --take-remote takes the remote's files, and keeps this device's in the history")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    std::filesystem::create_directories(Dir(a) / "archive");
    {
        std::ofstream(Dir(a) / "archive" / "old.bin") << "attachment\n";
    }
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    REQUIRE(std::filesystem::exists(Dir(b) / "archive" / "old.bin"));

    std::filesystem::remove(Dir(a) / "archive" / "old.bin");
    REQUIRE(a.Run({ "touch", "/from-a" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "touch", "/from-b" }) == sdk::ExitCode::Ok);

    b.ClearOutput();
    CHECK(b.Run({ "git", "sync", "--take-remote" }) == sdk::ExitCode::Ok);
    CHECK(b.Err().find("took the vault from origin/main; this device's stays in the history") != std::string::npos);
    CHECK(Has(b.OnDisk(), "/from-a"));
    CHECK_FALSE(Has(b.OnDisk(), "/from-b"));
    CHECK_FALSE(std::filesystem::exists(Dir(b) / "archive" / "old.bin"));        // removed there, so removed here
    CHECK(In(b, { "log", "-1", "--format=%p" }).find(' ') != std::string::npos); // two parents
    CHECK(In(b, { "status", "--porcelain" }).empty());

    // The first device just pulls the merge and the other device's commit; its vault is the one both have now.
    a.ClearOutput();
    CHECK(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(a.Err() == "pash: pulled 2 commits from origin/main\n");
}

TEST_CASE("git sync --keep-local pushes this device's vault over the remote's")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);

    REQUIRE(a.Run({ "touch", "/from-a" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "touch", "/from-b" }) == sdk::ExitCode::Ok);

    b.ClearOutput();
    CHECK(b.Run({ "git", "sync", "--keep-local" }) == sdk::ExitCode::Ok);
    CHECK(b.Err().find("kept this device's vault on origin/main; the other one stays in the history") !=
          std::string::npos);
    CHECK(Has(b.OnDisk(), "/from-b"));
    CHECK_FALSE(Has(b.OnDisk(), "/from-a"));

    a.ClearOutput();
    CHECK(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(a.Err() == "pash: pulled 2 commits from origin/main; the vault changed\n");
    CHECK(Has(a.OnDisk(), "/from-b"));

    // With nothing to choose between, an override is refused.
    b.ClearOutput();
    CHECK(b.Run({ "git", "sync", "--keep-local" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("so there is no side to choose") != std::string::npos);
}

TEST_CASE("a vault from the remote that pash cannot read never reaches the working tree")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    const std::vector<std::byte> before = core::ReadFile(Dir(b) / "pash.db", core::kMaxVaultFileSize);
    const std::string head = In(b, { "rev-parse", "HEAD" });

    // Someone pushes something else as pash.db.
    {
        std::ofstream(Dir(a) / "pash.db", std::ios::binary | std::ios::trunc) << "not a vault";
    }
    In(a, { "commit", "-q", "-am", "Break it" });
    In(a, { "push", "-q", "origin", "main" });

    b.ClearOutput();
    CHECK(b.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("the vault on origin/main cannot be used: not a pash vault") != std::string::npos);
    CHECK(core::ReadFile(Dir(b) / "pash.db", core::kMaxVaultFileSize) == before);
    CHECK(In(b, { "rev-parse", "HEAD" }) == head);
}

TEST_CASE("git status and git log describe the repository")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture f(FillVault, NoTerminal());
    REQUIRE(f.Run({ "git", "init", remote.path.string() }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "branch  main\n"
                     "remote  " +
                         remote.path.string() +
                         "\n"
                         "vault   committed\n"
                         "sync    not shared yet: git sync shares it\n");

    REQUIRE(f.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(f.Run({ "touch", "/new" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("vault   changed since the last commit\n") != std::string::npos);
    CHECK(f.Out().find("sync    up to date (as of the last fetch)\n") != std::string::npos);

    REQUIRE(f.Run({ "git", "sync", "-m", "Second" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "log" }) == sdk::ExitCode::Ok);
    const std::string log = f.Out();
    CHECK(log.find("Second\n") != std::string::npos);
    CHECK(log.find("Add the vault\n") != std::string::npos);
    CHECK(log.find(" UTC") == std::string::npos);
    f.ClearOutput();
    CHECK(f.Run({ "git", "log", "-n", "1" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find("Second\n") != std::string::npos);
    CHECK(f.Out().find("Add the vault") == std::string::npos);
    CHECK(f.Run({ "git", "log", "-n", "0" }) == sdk::ExitCode::Usage);
}

TEST_CASE("git remote shows, sets and removes the remote, credentials masked")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    REQUIRE(f.Run({ "git", "init" }) == sdk::ExitCode::Ok);
    f.ClearOutput();
    CHECK(f.Run({ "git", "remote" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("profile 'alice' has no remote") != std::string::npos);

    f.ClearOutput();
    CHECK(f.Run({ "git", "remote", "https://alice:t0ken@example.com/me/vault.git" }) == sdk::ExitCode::Ok);
    CHECK(f.Err() == "pash: the remote is 'https://***@example.com/me/vault.git'; share the vault on it with: "
                     "git sync\n");
    f.ClearOutput();
    CHECK(f.Run({ "git", "remote" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == "https://***@example.com/me/vault.git\n");
    CHECK(In(f, { "remote", "get-url", "origin" }) == "https://alice:t0ken@example.com/me/vault.git");

    constexpr auto depth = console::ColorDepth::Basic;
    f.fake.console.SetColors(depth, depth, depth);
    const auto link = console::Paint("https://***@example.com/me/vault.git", console::styles::Link, depth);
    f.ClearOutput();
    REQUIRE(f.Run({ "git", "remote" }) == sdk::ExitCode::Ok);
    CHECK(f.Out() == link + "\n");
    f.ClearOutput();
    REQUIRE(f.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().find(link) != std::string::npos);
    CHECK(f.Out().find("t0ken") == std::string::npos);

    CHECK(f.Run({ "git", "remote", "git@example.com:me/vault.git" }) == sdk::ExitCode::Ok);
    CHECK(In(f, { "remote", "get-url", "origin" }) == "git@example.com:me/vault.git"); // ssh: left as it is
    CHECK(f.Run({ "git", "remote", "--remove" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "git", "remote", "--remove" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "git", "remote", "x", "--remove" }) == sdk::ExitCode::Usage);
}

TEST_CASE("git clone makes a profile of the remote's vault, named after the URL by default")
{
    SKIP_WITHOUT_GIT();
    Remote remote; // its HEAD names master, while pash pushes main
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());

    CHECK(b.Run({ "git", "clone", remote.path.string() }) == sdk::ExitCode::Ok);
    CHECK(b.Err() ==
          "pash: cloned profile 'remote' from '" + remote.path.string() + "'\npash: use it with: pash -u remote ls\n");
    CHECK(VaultRootEntries(b) == std::vector<std::string>{ "remote" });
    CHECK(Git(b.programs.gitConfig,
              { "-C", Dir(b, "remote").string(), "rev-parse", "--abbrev-ref", "main@{upstream}" }) == "origin/main");
    b.ClearOutput();
    CHECK(b.Run({ "ls", "/work" }) == sdk::ExitCode::Ok); // the only profile: picked, and opened with the password
    CHECK(b.Out().find("github") != std::string::npos);
    CHECK(b.Run({ "git", "status" }) == sdk::ExitCode::Ok);
    CHECK(b.Out().find("sync    up to date (as of the last fetch)") != std::string::npos);

    // A remote whose HEAD names the vault's branch; in the shell, the hint says how to switch to it.
    Git(remote.dir / "gitconfig", { "--git-dir", remote.path.string(), "symbolic-ref", "HEAD", "refs/heads/main" });
    b.ClearOutput();
    CHECK(b.Repl("git clone " + QuoteWord(remote.path.string()) + " work") == sdk::ExitCode::Ok);
    CHECK(b.Err().find("pash: use it with: profile use work\n") != std::string::npos);
    CHECK(std::filesystem::exists(Dir(b, "work") / "pash.db"));
    CHECK(std::filesystem::exists(Dir(b, "work") / ".git" / "info" / "attributes"));
}

TEST_CASE("a clone that fails leaves nothing behind")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    CommandFixture b({}, SecondDevice());
    const auto clone = [&](std::vector<std::string> args) {
        b.ClearOutput();
        args.insert(args.begin(), { "git", "clone" });
        return b.Run(args);
    };

    CHECK(clone({ remote.path.string(), "bob" }) == sdk::ExitCode::Error); // nothing shared there yet
    CHECK(b.Err().find("the remote holds no vault yet") != std::string::npos);
    CHECK(clone({ (remote.dir / "missing.git").string(), "bob" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("git clone failed") != std::string::npos);
    CHECK(clone({ "ext::sh -c touch% /tmp/pwned", "bob" }) == sdk::ExitCode::Usage);
    CHECK(clone({ (remote.dir / "my.vault.git").string() }) == sdk::ExitCode::Usage);
    CHECK(b.Err().find("the URL does not end in a profile name") != std::string::npos);
    CHECK(b.Err().find("hint: give one: git clone URL PROFILE") != std::string::npos);
    CHECK(VaultRootEntries(b).empty());

    // Something else than a vault, or with this device's files in it.
    Share(a, remote);
    {
        std::ofstream(Dir(a) / "pash.lock") << "";
    }
    In(a, { "add", "-f", "pash.lock" });
    In(a, { "commit", "-q", "-m", "Share the lock" });
    In(a, { "push", "-q", "origin", "main" });
    CHECK(clone({ remote.path.string(), "bob" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("'pash.lock' came with the vault of profile 'bob'") != std::string::npos);

    {
        std::ofstream(Dir(a) / "pash.db", std::ios::binary | std::ios::trunc) << "not a vault";
    }
    In(a, { "commit", "-q", "-am", "Break it" });
    In(a, { "push", "-q", "origin", "main" });
    CHECK(clone({ remote.path.string(), "bob" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("the vault on origin/main cannot be used: not a pash vault") != std::string::npos);
    CHECK(VaultRootEntries(b).empty());

    // A name that is taken, also in another case.
    b.home.CreateProfile("bob", "password1");
    CHECK(clone({ remote.path.string(), "BOB" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("profile 'bob' already exists") != std::string::npos);
    CHECK(VaultRootEntries(b) == std::vector<std::string>{ "bob" });
}

/// Two devices that changed the vault since the last sync: the first has shared its change, the second has not.
void Diverge(CommandFixture& a, CommandFixture& b, const std::vector<std::vector<std::string>>& onA,
             const std::vector<std::vector<std::string>>& onB)
{
    for (const std::vector<std::string>& line : onA)
    {
        REQUIRE(a.Run(line) == sdk::ExitCode::Ok);
    }
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    for (const std::vector<std::string>& line : onB)
    {
        REQUIRE(b.Run(line) == sdk::ExitCode::Ok);
    }
    REQUIRE(b.Run({ "git", "sync" }) == sdk::ExitCode::Error); // stops: both changed it
    a.ClearOutput();
    b.ClearOutput();
}

TEST_CASE("git merge brings both devices' changes together, and git sync shares the merge")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    Diverge(a, b, { { "edit", "/work/github", "user", "from-a" }, { "touch", "/work/only-a" } },
            { { "edit", "/home/mail", "user", "from-b" }, { "touch", "/work/only-b" } });

    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Ok);
    CHECK(b.Err() == "pash: merged origin/main: 2 changes taken\npash: share the merge with: git sync\n");
    const core::Vault merged = b.OnDisk();
    CHECK(merged.GetField(P("/work/github"), "user").value == "from-a");
    CHECK(merged.GetField(P("/home/mail"), "user").value == "from-b");
    CHECK(Has(merged, "/work/only-a"));
    CHECK(Has(merged, "/work/only-b"));
    CHECK(In(b, { "log", "-1", "--format=%s|%an" }) == "Merge origin/main|alice");
    CHECK(In(b, { "log", "-1", "--format=%p" }).find(' ') != std::string::npos); // two parents
    CHECK(In(b, { "status", "--porcelain" }).empty());

    b.ClearOutput();
    CHECK(b.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(b.Err() == "pash: pushed 2 commits to origin/main\n");
    CHECK(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(Has(a.OnDisk(), "/work/only-b"));
    CHECK(In(a, { "rev-parse", "HEAD^{tree}" }) == In(b, { "rev-parse", "HEAD^{tree}" }));

    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("nothing to merge: origin/main has nothing this device lacks") != std::string::npos);
}

TEST_CASE("git merge keeps both versions of an entry changed on both sides, and lets a change beat a removal")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    Diverge(a, b,
            { { "edit", "/work/github", "user", "from-a" },
              { "rm", "-f", "/home/mail" },
              { "edit", "/work/gitlab", "user", "from-a" } },
            { { "edit", "/work/github", "user", "from-b" },
              { "edit", "/home/mail", "user", "from-b" },
              { "rm", "-f", "/work/gitlab" } });

    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Ok);
    CHECK(b.Err() == "pash: merged origin/main: 0 changes taken, 1 conflict\n"
                     "  /home/mail: removed on origin/main, but changed here: kept\n"
                     "  /work/github: changed on both sides; the version on origin/main is /work/github (remote)\n"
                     "  /work/gitlab: removed here, but changed on origin/main: back from there\n"
                     "pash: keep what you need of each copy; then share the merge with: git sync\n");
    const core::Vault merged = b.OnDisk();
    CHECK(merged.GetField(P("/work/github"), "user").value == "from-b");
    CHECK(merged.GetField(P("/work/github (remote)"), "user").value == "from-a");
    CHECK(merged.GetField(P("/home/mail"), "user").value == "from-b");
    CHECK(merged.GetField(P("/work/gitlab"), "user").value == "from-a");
}

TEST_CASE("a merge that cannot be committed leaves the merged vault saved, and running it again commits it")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    Diverge(a, b, { { "touch", "/from-a" } }, { { "touch", "/from-b" } });
    const std::string head = In(b, { "rev-parse", "HEAD" });

    *b.programs.standIn = [config = b.programs.gitConfig](const platform::SpawnSpec& spec) {
        if (std::find(spec.argv.begin(), spec.argv.end(), "update-ref") != spec.argv.end())
        {
            platform::SpawnResult refused;
            refused.exitCode = 1;
            return refused;
        }
        platform::SpawnSpec isolated = spec;
        Programs::Isolate(isolated, config);
        return platform::Spawn(isolated);
    };
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(
        b.Err().find("pash: git: the merged vault is saved, but the merge was not committed: git update-ref failed") !=
        std::string::npos);
    CHECK(b.Err().find("hint: run git merge again, then git sync") != std::string::npos);
    CHECK(Has(b.OnDisk(), "/from-a"));
    CHECK(In(b, { "rev-parse", "HEAD" }) == head);

    *b.programs.standIn = {};
    const auto generation = [&] { return b.home.profiles.StoreFor("alice").Inspect().header.generation; };
    const auto saved = generation();
    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Ok);
    CHECK(b.Err().find("pash: merged origin/main: 0 changes taken\n") == 0);
    CHECK(generation() == saved); // merged already: nothing new to save
    CHECK(In(b, { "rev-parse", "HEAD^1" }) == head);
    CHECK(In(b, { "status", "--porcelain" }).empty());
}

TEST_CASE("git merge never undoes a master password changed on the remote")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    Share(a, remote);
    CommandOptions options = SecondDevice();
    options.passwords = {
        "password1",                           // touch
        "password1", "password2",              // merge: unlock, then the copy on origin/main
        "password1", "password2",              // profile passwd: the current one, then the new one
        "password2", "password2", "password1", // merge: unlock, the copy on origin/main, the last common version
    };
    CommandFixture b({}, options);
    CloneInto(b, remote);
    {
        // Then the first device adds an entry and sets another master password.
        const core::VaultStore store = a.home.profiles.StoreFor("alice");
        const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString("password1"));
        vault.GetVault().CreateEntry(P("/from-a"));
        (void)store.ChangePassword(lock, vault, algo::SecureString("password2"));
    }
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "touch", "/from-b" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "git", "sync" }) == sdk::ExitCode::Error);

    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("the master password was changed on origin/main") != std::string::npos);
    CHECK(b.Err().find("hint: set the same here with: profile passwd; then run git merge again") != std::string::npos);
    REQUIRE(b.source->requests.size() == 3);
    CHECK(b.source->requests[2].purpose == PasswordPurpose::Copy);

    REQUIRE(b.Run({ "profile", "passwd" }) == sdk::ExitCode::Ok);
    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Ok);
    CHECK(b.Err().find("pash: merged origin/main: 1 change taken") == 0);
    const core::VaultStore store = b.home.profiles.StoreFor("alice");
    const core::FileLock lock = store.Lock(core::LockMode::Shared, kShortLockTimeout);
    const core::UnlockedVault merged = store.Open(lock, algo::SecureString("password2"));
    CHECK(Has(merged.GetVault(), "/from-a"));
    CHECK(Has(merged.GetVault(), "/from-b"));
}

TEST_CASE("git merge needs something to merge, and a vault on the remote")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    REQUIRE(a.Run({ "git", "init", remote.path.string() }) == sdk::ExitCode::Ok);
    a.ClearOutput();
    CHECK(a.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(a.Err().find("nothing to merge: origin/main was never fetched") != std::string::npos);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);

    CommandFixture b({}, SecondDevice());
    CloneInto(b, remote);
    REQUIRE(a.Run({ "touch", "/from-a" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "git", "sync" }) == sdk::ExitCode::Ok); // pulls, nothing to merge
    REQUIRE(a.Run({ "touch", "/again" }) == sdk::ExitCode::Ok);
    REQUIRE(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    In(b, { "fetch", "-q", "origin" }); // fetched, and only the remote changed since
    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("nothing to merge: only origin/main changed the vault") != std::string::npos);
    CHECK(b.Err().find("hint: take its vault with: git sync") != std::string::npos);

    // A remote whose vault was removed.
    In(a, { "rm", "-q", "pash.db" });
    In(a, { "commit", "-q", "-m", "Remove the vault" });
    In(a, { "push", "-q", "origin", "main" });
    REQUIRE(b.Run({ "touch", "/from-b" }) == sdk::ExitCode::Ok);
    REQUIRE(b.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    b.ClearOutput();
    CHECK(b.Run({ "git", "merge" }) == sdk::ExitCode::Error);
    CHECK(b.Err().find("origin/main has no vault") != std::string::npos);
    CHECK(b.Err().find("hint: keep this device's vault there with: git sync --keep-local") != std::string::npos);
}

TEST_CASE("git merge also joins a vault with a history of its own")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture a(FillVault, NoTerminal());
    REQUIRE(a.Run({ "touch", "/only-a" }) == sdk::ExitCode::Ok);
    Share(a, remote);
    CommandFixture c(FillVault, NoTerminal()); // another vault: its own salt, the same password
    REQUIRE(c.Run({ "touch", "/only-c" }) == sdk::ExitCode::Ok);
    REQUIRE(c.Run({ "git", "init", remote.path.string() }) == sdk::ExitCode::Ok);
    c.ClearOutput();
    CHECK(c.Run({ "git", "sync" }) == sdk::ExitCode::Error);
    CHECK(c.Err().find("origin/main holds another vault, with a history of its own") != std::string::npos);
    CHECK(c.Err().find("hint: merge the two with: git merge") != std::string::npos);

    c.ClearOutput();
    CHECK(c.Run({ "git", "merge" }) == sdk::ExitCode::Ok);
    CHECK(c.Err().find("pash: merged origin/main: 1 change taken") == 0); // what both have alike is no change
    CHECK(Has(c.OnDisk(), "/only-a"));
    CHECK(Has(c.OnDisk(), "/only-c"));
    CHECK(c.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(a.Run({ "git", "sync" }) == sdk::ExitCode::Ok);
    CHECK(Has(a.OnDisk(), "/only-c"));
}

TEST_CASE("git through a stand-in: interrupted, and a program that is not there")
{
    SKIP_WITHOUT_GIT();
    CommandFixture f(FillVault, NoTerminal());
    std::filesystem::create_directories(Dir(f) / ".git");
    *f.programs.standIn = [](const platform::SpawnSpec& spec) {
        // The repository is named exactly: git cannot find another one. Nobody else is named in commits.
        bool gitDir = false;
        for (const auto& [name, value] : spec.environment)
        {
            gitDir = gitDir || name == "GIT_DIR";
        }
        CHECK(gitDir);
        const auto has = [](const std::vector<std::string>& list, std::string_view item) {
            return std::find(list.begin(), list.end(), item) != list.end();
        };
        CHECK(has(spec.unsetEnvironment, "GIT_AUTHOR_NAME"));
        CHECK(has(spec.unsetEnvironment, "GIT_COMMITTER_EMAIL"));
        CHECK(has(spec.unsetEnvironment, "EMAIL"));
        CHECK(has(spec.argv, "user.name=alice"));
        platform::SpawnResult result;
        result.exitCode = 130;
        result.interrupted = true;
        return result;
    };
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Interrupted);
    CHECK(f.Err().find("was interrupted") != std::string::npos);

    {
        std::ofstream(f.home.dir / ".pash.conf") << "git.program = /nonexistent/bin/git\n";
    }
    (void)f.shell.ReloadConfig();
    f.ClearOutput();
    CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("cannot find the git program '/nonexistent/bin/git' (git.program in the configuration file)") !=
          std::string::npos);
    CHECK(f.Err().find("hint: install git, or give its path: config git.program PATH") != std::string::npos);

    f.ClearOutput();
    CHECK(f.Run({ "config", "git.program", "bin/git" }) == sdk::ExitCode::Usage);
    CHECK(f.Err().find("must be a name to look up in PATH, or an absolute path") != std::string::npos);
}

TEST_CASE("git subcommands that only read share the lock; the others need it alone")
{
    SKIP_WITHOUT_GIT();
    Remote remote;
    CommandFixture f(FillVault, NoTerminal());
    Share(f, remote);
    {
        // Another pash process reads the vault meanwhile.
        const core::VaultStore store = f.home.profiles.StoreFor("alice");
        const core::FileLock reader = store.Lock(core::LockMode::Shared, kShortLockTimeout);
        CHECK(f.Run({ "git", "status" }) == sdk::ExitCode::Ok);
        CHECK(f.Run({ "git", "log" }) == sdk::ExitCode::Ok);
        CHECK(f.Run({ "git", "remote" }) == sdk::ExitCode::Ok);
        f.ClearOutput();
        CHECK(f.Run({ "git", "remote", "--remove" }) == sdk::ExitCode::Busy);
        CHECK(f.Err().find("in use") != std::string::npos);
    }
    CHECK(f.Run({ "git", "remote", "--remove" }) == sdk::ExitCode::Ok);
}
