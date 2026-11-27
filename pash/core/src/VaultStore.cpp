#include "pash/core/VaultStore.h"

#include "pash/core/Error.h"
#include "pash/core/Files.h"

#include "Container.h"
#include "Text.h"

#include <pash/algo/Random.h>

#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace pash::core
{

namespace
{

using detail::QuotePath;

/**
 * @brief The vault file's bytes, read once and checked.
 */
struct Snapshot
{
    std::vector<std::byte> bytes;
    detail::ParsedContainer parsed;
};

} // namespace

// ---- UnlockedVault -------------------------------------------------------------------------------------------------

UnlockedVault::UnlockedVault(Vault vault, const VaultHeader& header, algo::Key key) noexcept
    : _vault(std::move(vault)), _header(header), _key(std::move(key))
{
}

UnlockedVault::UnlockedVault(UnlockedVault&& other) noexcept = default;
UnlockedVault& UnlockedVault::operator=(UnlockedVault&& other) noexcept = default;
UnlockedVault::~UnlockedVault() = default;

std::optional<Vault> UnlockedVault::OpenCopy(std::span<const std::byte> file) const
{
    const detail::ParsedContainer parsed = detail::ParseContainer(file);
    if (parsed.header.salt != _header.salt || parsed.header.kdf != _header.kdf)
    {
        return std::nullopt;
    }
    return detail::OpenContainer(file, parsed, _key);
}

bool UnlockedVault::HasPassword(const algo::SecureString& password) const
{
    return detail::DeriveVaultKey(password, _header) == _key;
}

// ---- VaultStore ----------------------------------------------------------------------------------------------------

namespace
{

Snapshot ReadSnapshot(const VaultStore& store)
{
    Snapshot snapshot;
    try
    {
        snapshot.bytes = ReadFile(store.DatabaseFile(), detail::kMaxFileSize);
    }
    catch (const NotFound&)
    {
        throw NotFound("there is no vault in " + QuotePath(store.Directory()));
    }
    snapshot.parsed = detail::ParseContainer(snapshot.bytes);
    return snapshot;
}

/**
 * @brief Read the file before writing it, and make sure it is the one this vault came from.
 */
Snapshot ReadForWrite(const VaultStore& store, const VaultHeader& expected)
{
    Snapshot snapshot;
    try
    {
        snapshot = ReadSnapshot(store);
    }
    catch (const NotFound&)
    {
        throw ConflictError("the vault was removed from disk; nothing was saved");
    }
    catch (const FormatError& e)
    {
        throw ConflictError(std::string("the vault on disk was replaced and cannot be read (") + e.what() +
                            "); nothing was saved");
    }
    if (snapshot.parsed.header != expected)
    {
        throw ConflictError("the vault changed on disk since it was opened; nothing was saved");
    }
    return snapshot;
}

} // namespace

VaultStore::VaultStore(const std::filesystem::path& directory)
    : _directory(std::filesystem::absolute(directory).lexically_normal())
{
}

std::filesystem::path VaultStore::DatabaseFile() const
{
    return _directory / kDatabaseName;
}

std::filesystem::path VaultStore::BackupFile() const
{
    return _directory / kBackupName;
}

std::filesystem::path VaultStore::LockFile() const
{
    return _directory / kLockName;
}

bool VaultStore::Exists() const
{
    std::error_code error;
    return std::filesystem::exists(DatabaseFile(), error);
}

VaultInfo VaultStore::Inspect() const
{
    const Snapshot snapshot = ReadSnapshot(*this);
    VaultInfo info;
    info.header = snapshot.parsed.header;
    info.size = snapshot.bytes.size();
    std::error_code error;
    info.modified = std::filesystem::last_write_time(DatabaseFile(), error);
    info.hasBackup = std::filesystem::exists(BackupFile(), error);
    return info;
}

FileLock VaultStore::Lock(LockMode mode, std::chrono::milliseconds timeout) const
{
    return FileLock::Acquire(LockFile(), mode, timeout);
}

void VaultStore::CheckLock(const FileLock& lock, bool exclusive) const
{
    if (!lock.Held())
    {
        throw std::logic_error("VaultStore: the lock passed is not held");
    }
    if (lock.Path() != LockFile())
    {
        throw std::logic_error("VaultStore: the lock passed is " + detail::PathText(lock.Path()) + ", not " +
                               detail::PathText(LockFile()));
    }
    if (exclusive && lock.Mode() != LockMode::Exclusive)
    {
        throw std::logic_error("VaultStore: writing needs the exclusive lock");
    }
}

UnlockedVault VaultStore::Create(const FileLock& exclusive, const algo::SecureString& password,
                                 const algo::KdfParams& kdf) const
{
    CheckLock(exclusive, true);
    if (Exists())
    {
        throw AlreadyExists("a vault already exists in " + QuotePath(_directory));
    }
    detail::ValidateUserKdf(kdf);

    const VaultHeader header = detail::NewHeader(kdf);
    algo::Key key = detail::DeriveVaultKey(password, header);
    Vault vault;
    WriteFileAtomically(DatabaseFile(), detail::SealContainer(vault, header, key));
    return UnlockedVault(std::move(vault), header, std::move(key));
}

UnlockedVault VaultStore::Open(const FileLock& lock, const algo::SecureString& password) const
{
    CheckLock(lock, false);
    const Snapshot snapshot = ReadSnapshot(*this);
    algo::Key key = detail::DeriveVaultKey(password, snapshot.parsed.header);
    Vault vault = detail::OpenContainer(snapshot.bytes, snapshot.parsed, key);
    return UnlockedVault(std::move(vault), snapshot.parsed.header, std::move(key));
}

UnlockedVault VaultStore::OpenBytes(std::span<const std::byte> file, const algo::SecureString& password)
{
    const detail::ParsedContainer parsed = detail::ParseContainer(file);
    algo::Key key = detail::DeriveVaultKey(password, parsed.header);
    Vault vault = detail::OpenContainer(file, parsed, key);
    return UnlockedVault(std::move(vault), parsed.header, std::move(key));
}

RefreshResult VaultStore::Refresh(const FileLock& lock, UnlockedVault& vault) const
{
    CheckLock(lock, false);
    const Snapshot snapshot = ReadSnapshot(*this);
    const VaultHeader& header = snapshot.parsed.header;
    if (header == vault._header)
    {
        return RefreshResult::Unchanged;
    }
    if (header.salt != vault._header.salt || header.kdf != vault._header.kdf)
    {
        return RefreshResult::NeedsPassword;
    }
    try
    {
        vault._vault = detail::OpenContainer(snapshot.bytes, snapshot.parsed, vault._key);
    }
    catch (const AuthError&)
    {
        return RefreshResult::NeedsPassword; // same salt and KDF, but not our key: let Open() decide
    }
    vault._header = header;
    return RefreshResult::Reloaded;
}

SaveResult VaultStore::Save(const FileLock& exclusive, UnlockedVault& vault) const
{
    CheckLock(exclusive, true);
    const Snapshot current = ReadForWrite(*this, vault._header);

    VaultHeader next = vault._header;
    detail::NewGeneration(next);
    const std::vector<std::byte> sealed = detail::SealContainer(vault._vault, next, vault._key);

    SaveResult result;
    try
    {
        WriteFileAtomically(BackupFile(), current.bytes);
    }
    catch (const Error& e)
    {
        result.backupError = std::string("cannot update the backup: ") + e.what();
    }
    WriteFileAtomically(DatabaseFile(), sealed);
    vault._header = next;

    RemoveStaleTemporaries();
    return result;
}

SaveResult VaultStore::ChangePassword(const FileLock& exclusive, UnlockedVault& vault,
                                      const algo::SecureString& newPassword, std::optional<algo::KdfParams> kdf) const
{
    CheckLock(exclusive, true);
    ReadForWrite(*this, vault._header);

    VaultHeader next = vault._header;
    next.kdf = kdf.value_or(next.kdf);
    detail::ValidateUserKdf(next.kdf);
    algo::RandomBytes(next.salt);
    detail::NewGeneration(next);
    algo::Key key = detail::DeriveVaultKey(newPassword, next);
    WriteFileAtomically(DatabaseFile(), detail::SealContainer(vault._vault, next, key));
    vault._header = next;
    vault._key = std::move(key);

    // The backup is still encrypted under the old password.
    SaveResult result;
    std::error_code error;
    std::filesystem::remove(BackupFile(), error);
    if (error)
    {
        result.backupError = "cannot remove the old backup " + QuotePath(BackupFile()) +
                             ", which the old password still opens: " + error.message();
    }
    RemoveStaleTemporaries();
    return result;
}

void VaultStore::Destroy(const FileLock& exclusive) const
{
    CheckLock(exclusive, true);
    for (const std::filesystem::path& file : { DatabaseFile(), BackupFile() })
    {
        std::error_code error;
        std::filesystem::remove(file, error);
        if (error)
        {
            throw IoError("cannot remove " + QuotePath(file), error);
        }
    }
    RemoveStaleTemporaries();
}

void VaultStore::RemoveStaleTemporaries() const noexcept
{
    // Crashes can leave "pash.db.<random>.tmp" and "pash.db.bak.<random>.tmp" behind. Under the exclusive lock, no
    // other pash process is writing any.
    static constexpr std::u8string_view kPrefix = u8"pash.db.";
    static constexpr std::u8string_view kSuffix = u8".tmp";
    try
    {
        std::error_code error;
        for (std::filesystem::directory_iterator entry(_directory, error), end; !error && entry != end;
             entry.increment(error))
        {
            const std::u8string name = entry->path().filename().u8string();
            if (name.size() > kPrefix.size() + kSuffix.size() && name.starts_with(kPrefix) && name.ends_with(kSuffix))
            {
                std::error_code ignored;
                std::filesystem::remove(entry->path(), ignored);
            }
        }
    }
    catch (...)
    {
        // Best effort, and never fatal: the save itself has succeeded.
    }
}

} // namespace pash::core
