#include "ShellTest.h"

#include "SessionImpl.h"
#include "Tokenizer.h"

#include "console/FakeTerminal.h"

#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <doctest/doctest.h>

#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;
using pash::console::test::FakeConsole;

namespace
{

/**
 * @brief A session over a temporary home, with a scripted password source.
 */
struct SessionFixture
{
    explicit SessionFixture(std::vector<std::string> passwords = {}, SessionSettings settings = {})
        : fake({ 40, 10 }, false, false), chain(fake.console, kShortLockTimeout),
          source(AddScripted(chain, std::move(passwords), false, 3)), session(home.profiles, chain, std::move(settings))
    {
    }

    TestHome home;
    FakeConsole fake;
    UnlockChain chain;
    ScriptedSource& source;
    SessionImpl session;
};

struct Failure
{
    sdk::ExitCode code = sdk::ExitCode::Ok;
    std::string message;
    std::string hint;
};

Failure FailureOf(const std::function<void()>& action)
{
    try
    {
        action();
    }
    catch (const sdk::Error& e)
    {
        return { e.Code(), e.what(), e.Hint() };
    }
    return {};
}

SessionSettings Settings(std::optional<std::string> user, std::optional<std::string> variable,
                         std::optional<std::string> defaultProfile)
{
    SessionSettings settings;
    settings.user = std::move(user);
    settings.userVariable = std::move(variable);
    settings.defaultProfile = std::move(defaultProfile);
    return settings;
}

void FillWork(core::Vault& vault)
{
    vault.CreateEntry(P("/work/github"));
    vault.CreateEntry(P("/work/old/thing"));
    vault.CreateEntry(P("/home/mail"));
}

} // namespace

TEST_CASE("Access::None resolves nothing, so it works without any profile")
{
    SessionFixture f;
    const Grant grant = f.session.Ensure(sdk::Access::None, 0);
    CHECK(grant.access == sdk::Access::None);
    CHECK_FALSE(grant.profile);
    CHECK_FALSE(grant.lock.Held());
    CHECK(f.source.requests.empty());
}

TEST_CASE("the profile comes from -u, then PASH_USER, then default-profile, then the only profile")
{
    SessionFixture none;
    Failure failure = FailureOf([&] { (void)none.session.ResolveProfile(); });
    CHECK(failure.message == "no profile found");
    CHECK(failure.hint == "create one with 'pash profile create <name>'");

    SessionFixture one;
    one.home.CreateProfile("alice", "password1");
    CHECK(one.session.ResolveProfile() == "alice");

    one.home.CreateProfile("bob", "password1");
    failure = FailureOf([&] { (void)one.session.ResolveProfile(); });
    CHECK(failure.code == sdk::ExitCode::Error);
    CHECK(failure.message.find("alice, bob") != std::string::npos);

    const auto resolve = [&](SessionSettings settings) {
        return SessionImpl(one.home.profiles, one.chain, std::move(settings)).ResolveProfile();
    };
    CHECK(resolve(Settings({}, {}, "bob")) == "bob");
    CHECK(resolve(Settings({}, "carol", "bob")) == "carol");
    CHECK(resolve(Settings("dave", "carol", "bob")) == "dave");
    // Empty values count as unset.
    CHECK(resolve(Settings("", "", "bob")) == "bob");
}

TEST_CASE("PassBashPro directories do not count as the only profile")
{
    SessionFixture f;
    f.home.CreateProfile("alice", "password1");
    f.home.profiles.CreateDirectory("old");
    std::ofstream(f.home.profiles.Root() / "old" / "config") << "x";
    std::ofstream(f.home.profiles.Root() / "old" / "data") << "x";
    CHECK(f.session.ResolveProfile() == "alice");

    const Failure failure = FailureOf([&] { (void)f.session.RequireProfile("old"); });
    CHECK(failure.message.find("PassBashPro") != std::string::npos);
    CHECK(failure.hint.find("import-legacy") != std::string::npos);
}

TEST_CASE("an unknown profile gets a helpful hint")
{
    SessionFixture f;
    f.home.CreateProfile("alice", "password1");
    Failure failure = FailureOf([&] { (void)f.session.RequireProfile("Alice"); });
    CHECK(failure.message == "no profile named 'Alice'");
    CHECK(failure.hint == "did you mean 'alice'?");

    failure = FailureOf([&] { (void)f.session.RequireProfile("bob"); });
    CHECK(failure.hint == "profiles: alice");

    CHECK_THROWS_AS((void)f.session.RequireProfile("bad name"), core::InvalidName);
}

TEST_CASE("Access::Profile resolves and locks the profile without a password")
{
    SessionFixture f;
    f.home.CreateProfile("alice", "password1");
    const core::VaultStore store = f.home.profiles.StoreFor("alice");

    Grant grant = f.session.Ensure(sdk::Access::Profile, 0);
    REQUIRE(grant.profile);
    CHECK(grant.profile->name == "alice");
    CHECK(grant.profile->directory == store.Directory());
    CHECK(grant.profile->vaultFile == store.DatabaseFile());
    CHECK(grant.lock.Mode() == core::LockMode::Shared);
    CHECK(grant.vault == nullptr);
    CHECK(f.source.requests.empty());
    // A shared lock lets other readers in.
    CHECK(store.Lock(core::LockMode::Shared, std::chrono::milliseconds(0)).Held());
    grant.ReleaseLock();

    const Grant modifying = f.session.Ensure(sdk::Access::Profile, sdk::CommandFlag::ModifiesFiles);
    CHECK(modifying.lock.Mode() == core::LockMode::Exclusive);
    CHECK_THROWS_AS((void)store.Lock(core::LockMode::Shared, std::chrono::milliseconds(0)), core::BusyError);
}

TEST_CASE("Read unlocks once; later commands reuse the key")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1", FillWork);

    {
        const Grant grant = f.session.Ensure(sdk::Access::Read, 0);
        REQUIRE(grant.vault);
        CHECK(grant.vault->GetVault().Find(P("/work/github")) != nullptr);
        CHECK(grant.lock.Mode() == core::LockMode::Shared);
        CHECK_FALSE(grant.reloaded);
    }
    CHECK(f.session.IsUnlocked());
    CHECK(f.session.VaultView() != nullptr);

    const Grant write = f.session.Ensure(sdk::Access::Write, 0);
    CHECK(write.lock.Mode() == core::LockMode::Exclusive);
    CHECK(f.source.requests.size() == 1);
}

TEST_CASE("Reauth always asks again and reads the file")
{
    SessionFixture f({ "password1", "password1" });
    f.home.CreateProfile("alice", "password1");
    (void)f.session.Ensure(sdk::Access::Read, 0);
    (void)f.session.Ensure(sdk::Access::Read, sdk::CommandFlag::Reauth);
    REQUIRE(f.source.requests.size() == 2);
    CHECK(f.source.requests[1].purpose == PasswordPurpose::Reauth);
}

TEST_CASE("a save by another process is picked up without a password")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1", FillWork);
    (void)f.session.Ensure(sdk::Access::Read, 0);

    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.CreateEntry(P("/new/entry")); });
    const Grant grant = f.session.Ensure(sdk::Access::Read, 0);
    CHECK(grant.reloaded);
    CHECK(grant.vault->GetVault().Find(P("/new/entry")) != nullptr);
    CHECK(f.source.requests.size() == 1);
}

TEST_CASE("after a reload the current group moves up if it is gone, and gone results leave gaps")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1", FillWork);
    (void)f.session.Ensure(sdk::Access::Read, 0);
    f.session.SetCwd(P("/work/old"));
    f.session.SetPathResults({ P("/work/old/thing"), P("/work/github"), P("/home/mail") });

    f.home.EditElsewhere("alice", "password1", [](core::Vault& v) { v.Remove(P("/work/old"), true); });
    const Grant grant = f.session.Ensure(sdk::Access::Read, 0);
    CHECK(grant.cwdMoved);
    CHECK(f.session.Cwd() == P("/work"));
    CHECK(f.session.PreviousCwd() == core::VaultPath());
    // The others keep their numbers: `rm $1` must still mean /work/github.
    CHECK_FALSE(f.session.Result(0));
    CHECK(f.session.ResultGone(0));
    CHECK(f.session.Result(1) == "/work/github");
    CHECK(f.session.Result(2) == "/home/mail");
    CHECK_FALSE(f.session.ResultGone(1));
    CHECK_FALSE(f.session.ResultGone(3)); // never was a result

    // A line that uses a gone result is a usage error saying so; the others still expand.
    CHECK(Tokenize("cat $1", f.session.LineExpansions()) == std::vector<std::string>{ "cat", "/work/github" });
    try
    {
        (void)Tokenize("cat $0", f.session.LineExpansions());
        FAIL("expected an error");
    }
    catch (const sdk::Error& e)
    {
        CHECK(std::string(e.what()) == "result $0 is gone");
        CHECK(e.Code() == sdk::ExitCode::Usage);
    }
}

TEST_CASE("results are $0 to $9, and a new list replaces only the slots it fills")
{
    SessionFixture f;
    std::vector<core::VaultPath> paths;
    for (int i = 0; i < 12; ++i)
    {
        paths.push_back(P("/p" + std::to_string(i)));
    }
    f.session.SetPathResults(paths);
    CHECK(f.session.Result(0) == "/p0");
    CHECK(f.session.Result(9) == "/p9");
    CHECK_FALSE(f.session.Result(10)); // only ten are kept

    // Four values: $0 to $3 change, $4 to $9 stay.
    const std::vector<std::string_view> values{ "pw0", "pw1", "pw2", "pw3" };
    f.session.SetValueResults(values);
    CHECK(f.session.Result(0) == "pw0");
    REQUIRE(f.session.ResultValue(3));
    CHECK(f.session.ResultValue(3)->View() == "pw3");
    CHECK_FALSE(f.session.ResultPath(3));
    CHECK(f.session.ResultPath(4) == P("/p4"));
    CHECK_FALSE(f.session.ResultValue(4));

    // An empty list changes nothing; two paths replace two values.
    f.session.SetPathResults({});
    CHECK(f.session.Result(0) == "pw0");
    f.session.SetPathResults({ P("/a"), P("/b") });
    CHECK(f.session.Result(1) == "/b");
    CHECK(f.session.Result(2) == "pw2");

    // The completer never sees a value; the tokenizer does.
    CHECK(Tokenize("echo $2", f.session.LineExpansions()) == std::vector<std::string>{ "echo", "pw2" });
    CHECK_THROWS_AS((void)Tokenize("echo $2", f.session.LineExpansions(false)), sdk::Error);

    f.session.ClearResults();
    for (std::size_t n = 0; n < sdk::kResultCount; ++n)
    {
        CHECK_FALSE(f.session.Result(n));
    }
}

TEST_CASE("RevalidatePaths checks the paths against the vault in memory, for the dispatcher after a save")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1", FillWork);
    CHECK_FALSE(f.session.RevalidatePaths()); // locked: nothing to check against
    Grant grant = f.session.Ensure(sdk::Access::Write, 0);
    f.session.SetCwd(P("/work/old"));
    f.session.SetPathResults({ P("/work/old/thing"), P("/home/mail") });

    grant.vault->GetVault().Remove(P("/work"), true);
    CHECK(f.session.RevalidatePaths());
    CHECK(f.session.Cwd() == core::VaultPath());
    CHECK(f.session.ResultGone(0));
    CHECK(f.session.Result(1) == "/home/mail");
    CHECK_FALSE(f.session.RevalidatePaths()); // nothing moves twice
}

TEST_CASE("variables are set, replaced, listed and unset, and survive lock")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1");
    CHECK_FALSE(f.session.Variable("x"));
    f.session.SetVariable("x", "1");
    f.session.SetVariable("b", "two words");
    f.session.SetVariable("x", "replaced");
    CHECK(f.session.Variable("x") == "replaced");
    CHECK(f.session.Variables().size() == 2);
    CHECK(f.session.Variables().begin()->first == "b"); // sorted by name

    (void)f.session.Ensure(sdk::Access::Read, 0);
    f.session.Lock();
    CHECK(f.session.Variable("b") == "two words");

    CHECK(f.session.UnsetVariable("b"));
    CHECK_FALSE(f.session.UnsetVariable("b"));
    f.session.ClearVariables();
    CHECK(f.session.Variables().empty());
}

TEST_CASE("a password changed elsewhere is asked for again")
{
    SessionFixture f({ "password1", "changed-password" });
    f.home.CreateProfile("alice", "password1");
    (void)f.session.Ensure(sdk::Access::Read, 0);

    {
        const core::VaultStore store = f.home.profiles.StoreFor("alice");
        const core::FileLock lock = store.Lock(core::LockMode::Exclusive, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString("password1"));
        (void)store.ChangePassword(lock, vault, algo::SecureString("changed-password"));
    }
    const Grant grant = f.session.Ensure(sdk::Access::Read, 0);
    CHECK(grant.vault);
    REQUIRE(f.source.requests.size() == 2);
    CHECK(f.source.requests[1].purpose == PasswordPurpose::Unlock);
}

TEST_CASE("Lock wipes the vault and the results but keeps the current group")
{
    SessionFixture f({ "password1", "password1" });
    f.home.CreateProfile("alice", "password1", FillWork);
    (void)f.session.Ensure(sdk::Access::Read, 0);
    f.session.SetCwd(P("/work"));
    f.session.SetPathResults({ P("/work/github") });
    const std::vector<std::string_view> values{ "secret" };
    f.session.SetValueResults(values);

    f.session.Lock();
    CHECK_FALSE(f.session.IsUnlocked());
    CHECK(f.session.VaultView() == nullptr);
    CHECK_FALSE(f.session.Result(0)); // values too: they may be passwords
    CHECK(f.session.Cwd() == P("/work"));

    (void)f.session.Ensure(sdk::Access::Read, 0);
    CHECK(f.source.requests.size() == 2);
}

TEST_CASE("a held lock makes Ensure busy")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1");
    const core::FileLock held = f.home.profiles.StoreFor("alice").Lock(core::LockMode::Exclusive, kShortLockTimeout);
    CHECK_THROWS_AS((void)f.session.Ensure(sdk::Access::Profile, 0), core::BusyError);
    CHECK_THROWS_AS((void)f.session.Ensure(sdk::Access::Read, 0), core::BusyError);
}

TEST_CASE("the interactive shell's profile beats -u, and switching starts afresh")
{
    SessionFixture f({ "password1", "password2" }, Settings("alice", {}, {}));
    f.home.CreateProfile("alice", "password1", FillWork);
    f.home.CreateProfile("bob", "password2");
    f.session.SetInteractive(true);
    CHECK(f.session.IsInteractive());

    (void)f.session.Ensure(sdk::Access::Read, 0);
    f.session.SetCwd(P("/work"));
    f.session.UseProfile("bob");
    CHECK(f.session.CurrentProfile() == "bob");
    CHECK_FALSE(f.session.IsUnlocked());
    CHECK(f.session.Cwd().IsRoot());

    const Grant grant = f.session.Ensure(sdk::Access::Read, 0);
    CHECK(grant.profile->name == "bob");
    CHECK(f.source.profiles.back() == "bob");

    CHECK_THROWS_AS(f.session.UseProfile("nobody"), sdk::Error);
    CHECK(f.session.CurrentProfile() == "bob");
}

TEST_CASE("ForgetProfile and RenameProfile keep the session consistent")
{
    SessionFixture f({ "password1" });
    f.home.CreateProfile("alice", "password1");
    f.session.SetInteractive(true);
    f.session.UseProfile("alice");
    (void)f.session.Ensure(sdk::Access::Read, 0);

    f.session.RenameProfile("alice", "carol");
    CHECK(f.session.CurrentProfile() == "carol");
    CHECK(f.session.IsUnlocked());

    f.session.ForgetProfile("carol");
    CHECK_FALSE(f.session.CurrentProfile());
    CHECK_FALSE(f.session.IsUnlocked());
}

TEST_CASE("the session's paths, scope and results")
{
    SessionFixture f;
    CHECK(f.session.Cwd().IsRoot());
    f.session.SetCwd(P("/work"));
    f.session.SetCwd(P("/home"));
    CHECK(f.session.Cwd() == P("/home"));
    CHECK(f.session.PreviousCwd() == P("/work"));
    CHECK(f.session.Resolve("mail") == P("/home/mail"));
    CHECK(f.session.Resolve("../work/x") == P("/work/x"));
    CHECK(f.session.Resolve("/abs") == P("/abs"));

    CHECK_FALSE(f.session.Scope());
    f.session.SetScope(P("/work/github"));
    CHECK(f.session.Scope() == P("/work/github"));

    f.session.SetPathResults({ P("/a"), P("/b c") });
    CHECK(f.session.Result(0) == "/a");
    CHECK(f.session.Result(1) == "/b c");
    CHECK_FALSE(f.session.Result(2));
}
