#include "TempDir.h"

#include <pash/core/Error.h>
#include <pash/core/Files.h>
#include <pash/core/VaultStore.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace pash;
using namespace std::chrono_literals;
using core::LockMode;
using core::RefreshResult;
using core::UnlockedVault;
using core::VaultPath;
using core::VaultStore;

namespace
{

// Tests use the cheapest Argon2 parameters; the default (64 MiB) is exercised in the algo tests.
constexpr algo::KdfParams kTiny{ .memoryKiB = 8, .passes = 1, .lanes = 1 };

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

std::uint64_t Little(const std::vector<std::byte>& bytes, std::size_t at, std::size_t size)
{
    std::uint64_t value = 0;
    for (std::size_t i = size; i > 0; --i)
    {
        value = (value << 8) | std::to_integer<std::uint8_t>(bytes[at + i - 1]);
    }
    return value;
}

/**
 * @brief How opening a damaged copy of a vault fails: "auth", "format", or "opened".
 */
std::string OpenOutcome(const std::vector<std::byte>& file, const algo::SecureString& password)
{
    const tests::TempDir dir;
    const VaultStore store(dir.Path());
    core::WriteFileAtomically(store.DatabaseFile(), file);
    const core::FileLock lock = store.Lock(LockMode::Shared, 0ms);
    try
    {
        (void)store.Open(lock, password);
        return "opened";
    }
    catch (const core::AuthError&)
    {
        return "auth";
    }
    catch (const core::FormatError&)
    {
        return "format";
    }
}

struct Fixture
{
    tests::TempDir dir;
    VaultStore store{ dir.Path() };
    algo::SecureString password{ "correct horse battery staple" };
};

} // namespace

TEST_CASE_FIXTURE(Fixture, "a vault is created, saved and opened again")
{
    CHECK_FALSE(store.Exists());
    CHECK_THROWS_AS((void)store.Inspect(), core::NotFound);
    CHECK(store.Directory() == dir.Path().lexically_normal());
    CHECK(store.DatabaseFile().filename() == "pash.db");

    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(lock, password, kTiny);
    CHECK(store.Exists());
    CHECK(vault.GetVault().Root().Empty());
    CHECK(vault.GetHeader().kdf == kTiny);
    CHECK_THROWS_AS((void)store.Create(lock, password, kTiny), core::AlreadyExists);

    vault.GetVault().CreateEntry(P("/work/github"));
    vault.GetVault().SetField(P("/work/github"), "password", "s3cret");
    const auto generation = vault.GetHeader().generation;
    const core::SaveResult saved = store.Save(lock, vault);
    CHECK(saved.backupError.empty());
    CHECK(vault.GetHeader().generation != generation);
    CHECK(vault.GetHeader().salt == store.Inspect().header.salt);

    const UnlockedVault reopened = store.Open(lock, password);
    CHECK(reopened.GetVault().GetField(P("/work/github"), "password").value == "s3cret");
    CHECK(reopened.GetVault().GetField(P("/work/github"), "password").sensitive);
    CHECK(reopened.GetHeader() == vault.GetHeader());
    CHECK_THROWS_WITH_AS((void)store.Open(lock, algo::SecureString("wrong")), "wrong password or corrupted vault",
                         core::AuthError);

    // The backup holds the version before the save: the empty vault.
    const tests::TempDir other;
    std::filesystem::copy_file(store.BackupFile(), other / "pash.db");
    const VaultStore backup(other.Path());
    const core::FileLock backupLock = backup.Lock(LockMode::Shared, 0ms);
    CHECK(backup.Open(backupLock, password).GetVault().Root().Empty());

    CHECK(dir.List() == std::vector<std::string>{ "pash.db", "pash.db.bak", "pash.lock" });
}

TEST_CASE_FIXTURE(Fixture, "the header is laid out as documented")
{
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    const UnlockedVault vault = store.Create(lock, password, { .memoryKiB = 16, .passes = 2, .lanes = 1 });
    const std::vector<std::byte> file = core::ReadFile(store.DatabaseFile(), 1 << 20);

    REQUIRE(file.size() > 88 + 16);
    CHECK(std::memcmp(file.data(), "PASHVLT\0", 8) == 0);
    CHECK(Little(file, 8, 2) == 1);   // format version
    CHECK(Little(file, 10, 1) == 1);  // Argon2id
    CHECK(Little(file, 11, 1) == 1);  // XChaCha20-Poly1305
    CHECK(Little(file, 12, 4) == 16); // memory
    CHECK(Little(file, 16, 4) == 2);  // passes
    CHECK(Little(file, 20, 4) == 1);  // lanes
    CHECK(std::equal(vault.GetHeader().salt.begin(), vault.GetHeader().salt.end(), file.begin() + 24));
    CHECK(std::equal(vault.GetHeader().generation.begin(), vault.GetHeader().generation.end(), file.begin() + 40));
    CHECK(Little(file, 80, 8) == file.size() - 88 - 16); // payload length

    const core::VaultInfo info = store.Inspect();
    CHECK(info.header == vault.GetHeader());
    CHECK(info.size == file.size());
    CHECK_FALSE(info.hasBackup);
}

TEST_CASE_FIXTURE(Fixture, "any change to the file is detected")
{
    std::vector<std::byte> file;
    {
        const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
        UnlockedVault vault = store.Create(lock, password, kTiny);
        vault.GetVault().CreateEntry(P("/e"));
        (void)store.Save(lock, vault);
        file = core::ReadFile(store.DatabaseFile(), 1 << 20);
    }
    REQUIRE(OpenOutcome(file, password) == "opened");

    // Every header byte is authenticated: a change is either rejected as a format error or fails the tag.
    for (std::size_t i = 0; i < 88; ++i)
    {
        CAPTURE(i);
        std::vector<std::byte> damaged = file;
        damaged[i] ^= std::byte{ 0x01 };
        const std::string outcome = OpenOutcome(damaged, password);
        CHECK(outcome != "opened");
        if (i < 12 || i >= 80)
        {
            CHECK(outcome == "format"); // magic, version, algorithm ids, payload length
        }
        if (i >= 24 && i < 80)
        {
            CHECK(outcome == "auth"); // salt, generation, nonce
        }
    }

    std::vector<std::byte> damaged = file;
    damaged[100] ^= std::byte{ 0x80 };
    CHECK(OpenOutcome(damaged, password) == "auth"); // ciphertext
    damaged = file;
    damaged.back() ^= std::byte{ 0x01 };
    CHECK(OpenOutcome(damaged, password) == "auth"); // tag
    damaged = file;
    damaged.pop_back();
    CHECK(OpenOutcome(damaged, password) == "format");
    damaged = file;
    damaged.push_back(std::byte{ 0 });
    CHECK(OpenOutcome(damaged, password) == "format");
    CHECK(OpenOutcome(std::vector<std::byte>(200, std::byte{ 'x' }), password) == "format");
    CHECK(OpenOutcome(file, algo::SecureString("wrong")) == "auth");
}

TEST_CASE_FIXTURE(Fixture, "a header cannot demand more than the KDF limits")
{
    {
        const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
        (void)store.Create(lock, password, kTiny);
    }
    std::vector<std::byte> file = core::ReadFile(store.DatabaseFile(), 1 << 20);
    file[16] = std::byte{ 11 }; // passes
    core::WriteFileAtomically(store.DatabaseFile(), file);
    CHECK_THROWS_WITH_AS((void)store.Inspect(),
                         "the vault header has unsupported Argon2 parameters: passes must be between 1 and 10, got 11",
                         core::FormatError);
}

TEST_CASE_FIXTURE(Fixture, "refreshing picks up other processes' saves")
{
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault mine = store.Create(lock, password, kTiny);
    // "Another process": a second opening of the same vault.
    UnlockedVault theirs = store.Open(lock, password);

    CHECK(store.Refresh(lock, mine) == RefreshResult::Unchanged);
    theirs.GetVault().CreateEntry(P("/theirs"));
    (void)store.Save(lock, theirs);
    CHECK(store.Refresh(lock, mine) == RefreshResult::Reloaded);
    CHECK(mine.GetVault().Find(P("/theirs")) != nullptr);
    CHECK(mine.GetHeader() == theirs.GetHeader());
    CHECK(store.Refresh(lock, mine) == RefreshResult::Unchanged);

    // A save from a stale copy is refused, and nothing is written.
    mine.GetVault().CreateEntry(P("/mine"));
    (void)store.Save(lock, mine);
    theirs.GetVault().CreateEntry(P("/lost"));
    CHECK_THROWS_WITH_AS((void)store.Save(lock, theirs),
                         "the vault changed on disk since it was opened; nothing was saved", core::ConflictError);
    CHECK(store.Inspect().header == mine.GetHeader());

    // Same salt and KDF, but the cached key no longer opens it: damaged in place.
    std::vector<std::byte> file = core::ReadFile(store.DatabaseFile(), 1 << 20);
    file[40] ^= std::byte{ 0x01 }; // the generation, so the header differs from ours
    core::WriteFileAtomically(store.DatabaseFile(), file);
    CHECK(store.Refresh(lock, mine) == RefreshResult::NeedsPassword);
    CHECK(mine.GetVault().Find(P("/mine")) != nullptr); // left untouched
}

TEST_CASE_FIXTURE(Fixture, "changing the password re-encrypts and drops the old backup")
{
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(lock, password, kTiny);
    UnlockedVault other = store.Open(lock, password);
    vault.GetVault().CreateEntry(P("/e"));
    (void)store.Save(lock, vault);
    REQUIRE(std::filesystem::exists(store.BackupFile()));
    const auto salt = vault.GetHeader().salt;

    const algo::SecureString newPassword("a new and better passphrase");
    const core::SaveResult changed = store.ChangePassword(lock, vault, newPassword);
    CHECK(changed.backupError.empty());
    CHECK(vault.GetHeader().salt != salt);
    CHECK_FALSE(std::filesystem::exists(store.BackupFile()));
    CHECK_THROWS_AS((void)store.Open(lock, password), core::AuthError);
    CHECK(store.Open(lock, newPassword).GetVault().Find(P("/e")) != nullptr);

    // Others need the new password; saving with the new key keeps working.
    CHECK(store.Refresh(lock, other) == RefreshResult::NeedsPassword);
    vault.GetVault().CreateEntry(P("/after"));
    (void)store.Save(lock, vault);
    CHECK(store.Open(lock, newPassword).GetVault().Find(P("/after")) != nullptr);

    // --rehash: new KDF parameters, checked first.
    const algo::KdfParams stronger{ .memoryKiB = 32, .passes = 2, .lanes = 1 };
    (void)store.ChangePassword(lock, vault, newPassword, stronger);
    CHECK(store.Inspect().header.kdf == stronger);
    const core::VaultHeader before = vault.GetHeader();
    CHECK_THROWS_AS((void)store.ChangePassword(lock, vault, newPassword, algo::KdfParams{ .passes = 0 }),
                    core::InvalidValue);
    CHECK(vault.GetHeader() == before);
    CHECK(store.Inspect().header == before);
}

TEST_CASE_FIXTURE(Fixture, "saving reports a failed backup but still saves")
{
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(lock, password, kTiny);
    std::filesystem::create_directory(store.BackupFile());
    core::WriteFileAtomically(store.BackupFile() / "blocker", tests::Bytes("x"));

    vault.GetVault().CreateEntry(P("/e"));
    const core::SaveResult result = store.Save(lock, vault);
    CHECK(result.backupError.find("cannot update the backup") == 0);
    CHECK(store.Open(lock, password).GetVault().Find(P("/e")) != nullptr);
}

TEST_CASE_FIXTURE(Fixture, "saving removes temporary files left by crashes, and only those")
{
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(lock, password, kTiny);
    core::WriteFileAtomically(dir / "pash.db.0123456789abcdef.tmp", tests::Bytes("x"));
    core::WriteFileAtomically(dir / "pash.db.bak.0123456789abcdef.tmp", tests::Bytes("x"));
    core::WriteFileAtomically(dir / "notes.tmp", tests::Bytes("x"));
    (void)store.Save(lock, vault);
    CHECK(dir.List() == std::vector<std::string>{ "notes.tmp", "pash.db", "pash.db.bak", "pash.lock" });
}

TEST_CASE_FIXTURE(Fixture, "a destroyed vault is gone for everyone")
{
    core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(lock, password, kTiny);
    (void)store.Save(lock, vault);
    store.Destroy(lock);
    CHECK_FALSE(store.Exists());
    CHECK_FALSE(std::filesystem::exists(store.BackupFile()));
    CHECK_THROWS_AS((void)store.Open(lock, password), core::NotFound);
    CHECK_THROWS_AS(store.Refresh(lock, vault), core::NotFound);
    CHECK_THROWS_AS((void)store.Save(lock, vault), core::ConflictError);
}

TEST_CASE_FIXTURE(Fixture, "operations insist on the right lock")
{
    core::FileLock exclusive = store.Lock(LockMode::Exclusive, 0ms);
    UnlockedVault vault = store.Create(exclusive, password, kTiny);
    exclusive.Release();

    CHECK_THROWS_AS((void)store.Open(exclusive, password), std::logic_error); // released
    CHECK_THROWS_AS((void)store.Open(core::FileLock(), password), std::logic_error);

    const core::FileLock shared = store.Lock(LockMode::Shared, 0ms);
    CHECK_NOTHROW((void)store.Open(shared, password));
    CHECK_NOTHROW((void)store.Refresh(shared, vault));
    CHECK_THROWS_AS((void)store.Save(shared, vault), std::logic_error);
    CHECK_THROWS_AS((void)store.ChangePassword(shared, vault, password), std::logic_error);
    CHECK_THROWS_AS(store.Destroy(shared), std::logic_error);

    const tests::TempDir elsewhere;
    const VaultStore other(elsewhere.Path());
    const core::FileLock foreign = other.Lock(LockMode::Exclusive, 0ms);
    CHECK_THROWS_AS((void)store.Open(foreign, password), std::logic_error);
    CHECK_THROWS_AS((void)store.Save(foreign, vault), std::logic_error);

    // A store for the same directory written differently accepts the same lock.
    const VaultStore same(dir.Path() / "." / "");
    CHECK_NOTHROW((void)same.Open(shared, password));
}

TEST_CASE("a store needs its directory")
{
    const tests::TempDir dir;
    const VaultStore store(dir / "missing");
    CHECK_FALSE(store.Exists());
    CHECK_THROWS_AS((void)store.Lock(LockMode::Exclusive, 0ms), core::NotFound);
}

TEST_CASE("a copy of a vault in memory: its header without a password, opened with the key or a password")
{
    const tests::TempDir dir;
    const VaultStore store(dir.Path());
    const algo::SecureString password("password1");
    const core::FileLock lock = store.Lock(LockMode::Exclusive, 0ms);
    core::UnlockedVault vault = store.Create(lock, password, kTiny);
    vault.GetVault().CreateEntry(P("/github"));
    (void)store.Save(lock, vault);
    const std::vector<std::byte> saved = core::ReadFile(store.DatabaseFile(), core::kMaxVaultFileSize);

    // The header needs no password, and anything else is refused.
    CHECK(core::ReadVaultHeader(saved) == vault.GetHeader());
    const std::string junk = "not a vault";
    CHECK_THROWS_AS((void)core::ReadVaultHeader(std::as_bytes(std::span(junk.data(), junk.size()))), core::FormatError);

    // A copy saved with the same salt opens with the vault's own key.
    const std::optional<core::Vault> copy = vault.OpenCopy(saved);
    REQUIRE(copy);
    CHECK(copy->Find(P("/github")) != nullptr);

    // Opened from memory with a password, it keeps its key.
    core::UnlockedVault opened = VaultStore::OpenBytes(saved, password);
    CHECK(opened.GetVault().Find(P("/github")) != nullptr);
    CHECK(opened.HasPassword(password));
    CHECK_FALSE(opened.HasPassword(algo::SecureString("password2")));
    CHECK_THROWS_AS((void)VaultStore::OpenBytes(saved, algo::SecureString("password2")), core::AuthError);

    // After a password change, the old copy has another salt: the key no longer applies, the old password does.
    (void)store.ChangePassword(lock, vault, algo::SecureString("password2"));
    CHECK_FALSE(vault.OpenCopy(saved));
    CHECK(vault.HasPassword(algo::SecureString("password2")));
    CHECK_FALSE(vault.HasPassword(password));
    CHECK(VaultStore::OpenBytes(saved, password).GetVault().Find(P("/github")) != nullptr);

    // Same salt, but damaged: the key fails.
    std::vector<std::byte> damaged = core::ReadFile(store.DatabaseFile(), core::kMaxVaultFileSize);
    damaged[damaged.size() - 1] ^= std::byte{ 1 };
    CHECK_THROWS_AS((void)vault.OpenCopy(damaged), core::AuthError);
}
