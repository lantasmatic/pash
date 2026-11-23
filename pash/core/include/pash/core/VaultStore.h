/**
 * @file VaultStore.h
 * @brief One vault directory on disk: create, open, refresh, save, change the password, destroy (ARCHITECTURE.md
 * §6.4-§6.7). For the shell only: plugins see the Vault, never the store, the lock or the key.
 * @details Core knows nothing about users or profiles. The shell maps a profile to a directory and drives a VaultStore
 * on it, which is all `profile create/info/passwd/delete`, one-shot commands and the REPL need.
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/FileLock.h"
#include "pash/core/Vault.h"

#include <pash/algo/Kdf.h>
#include <pash/algo/Key.h>
#include <pash/algo/SecureString.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace pash::core
{

/**
 * @brief The plaintext, authenticated part of a pash.db header that callers care about.
 */
struct VaultHeader
{
    algo::KdfParams kdf;                           ///< Argon2id cost; raised with `profile passwd --rehash`
    std::array<std::byte, algo::kSaltSize> salt{}; ///< new on every password change
    std::array<std::byte, 16> generation{};        ///< new on every save; detects changes by others

    friend bool operator==(const VaultHeader&, const VaultHeader&) = default;
};

/**
 * @brief What can be learnt about a vault without its password, for `profile info`.
 */
struct VaultInfo
{
    VaultHeader header;
    std::uintmax_t size = 0;                    ///< of pash.db, in bytes
    std::filesystem::file_time_type modified{}; ///< of pash.db
    bool hasBackup = false;                     ///< whether pash.db.bak exists
};

/**
 * @brief The outcome of VaultStore::Refresh().
 */
enum class RefreshResult : std::uint8_t
{
    Unchanged,     ///< nobody saved since this process last read or wrote the file
    Reloaded,      ///< someone saved with the same password; the vault was reloaded with the cached key
    NeedsPassword, ///< the password or KDF changed, or the cached key no longer opens the file; call Open() again
};

/**
 * @brief The outcome of a successful save.
 */
struct SaveResult
{
    /**
     * @brief Why the backup step failed, or empty. The save itself succeeded; the shell shows this as a warning.
     */
    std::string backupError;
};

/**
 * @brief An opened vault: the tree, its header and the key, which never leaves core.
 * @details Move-only. The key is wiped when the object is destroyed, so the shell destroys it to lock.
 */
class PASH_CORE_API UnlockedVault
{
public:
    UnlockedVault(UnlockedVault&& other) noexcept;
    UnlockedVault& operator=(UnlockedVault&& other) noexcept;
    UnlockedVault(const UnlockedVault&) = delete;
    UnlockedVault& operator=(const UnlockedVault&) = delete;
    ~UnlockedVault();

    Vault& GetVault() noexcept
    {
        return _vault;
    }

    const Vault& GetVault() const noexcept
    {
        return _vault;
    }

    const VaultHeader& GetHeader() const noexcept
    {
        return _header;
    }

private:
    friend class VaultStore;

    UnlockedVault(Vault vault, const VaultHeader& header, algo::Key key) noexcept;

    Vault _vault;
    VaultHeader _header;
    algo::Key _key;
};

/**
 * @brief A vault directory: `pash.db`, its backup `pash.db.bak`, and the lock file `pash.lock`.
 * @details
 * - **Locks as proof.** Every operation that touches the vault takes the FileLock from Lock() as a token: it must be
 *   held, be this store's lock file, and be exclusive where the operation writes. A wrong token is a bug in the caller
 *   and throws std::logic_error.
 * - **Re-authentication** is Open() under the lock: a cached key would still accept the old password after another
 *   process changed it.
 * - **Deleting a profile:** take the exclusive lock, Destroy(), release the lock, then remove the directory. Later
 *   processes see NotFound. On Windows the directory cannot be removed or renamed while the lock is held.
 * - Not thread-safe.
 */
class PASH_CORE_API VaultStore
{
public:
    static constexpr std::string_view kDatabaseName = "pash.db";
    static constexpr std::string_view kBackupName = "pash.db.bak";
    static constexpr std::string_view kLockName = "pash.lock";

    /**
     * @brief A store for the directory, made absolute and normalised. Nothing is touched yet.
     */
    explicit VaultStore(const std::filesystem::path& directory);

    const std::filesystem::path& Directory() const noexcept
    {
        return _directory;
    }

    std::filesystem::path DatabaseFile() const;
    std::filesystem::path BackupFile() const;
    std::filesystem::path LockFile() const;

    /**
     * @brief Whether pash.db exists.
     */
    bool Exists() const;

    /**
     * @brief Read the header without a password or a lock.
     * @throws NotFound If there is no vault. FormatError If pash.db is not a vault pash can read. IoError
     */
    VaultInfo Inspect() const;

    /**
     * @brief Take this store's lock: Shared to read, Exclusive to write.
     * @throws BusyError, NotFound (no directory), IoError
     */
    [[nodiscard]] FileLock Lock(LockMode mode, std::chrono::milliseconds timeout) const;

    /**
     * @brief Create an empty vault. The directory must exist; the shell creates it (mode 0700).
     * @throws AlreadyExists If pash.db exists. InvalidValue If the KDF parameters are out of range. IoError
     */
    [[nodiscard]] UnlockedVault Create(const FileLock& exclusive, const algo::SecureString& password,
                                       const algo::KdfParams& kdf = {}) const;

    /**
     * @brief Open the vault with a password. This is also how a password is re-checked (`Reauth`).
     * @throws NotFound If there is no vault. AuthError "wrong password or corrupted vault". FormatError, IoError
     */
    [[nodiscard]] UnlockedVault Open(const FileLock& lock, const algo::SecureString& password) const;

    /**
     * @brief Pick up changes other processes saved, without asking for the password when it did not change. Any
     * in-memory changes are discarded: pash saves after every command. After Reloaded, the caller re-checks its
     * current group and `$N` results, which may be gone.
     * @throws NotFound If the vault was removed. FormatError, IoError
     */
    RefreshResult Refresh(const FileLock& lock, UnlockedVault& vault) const;

    /**
     * @brief Save atomically.
     * @details
     * 1. Read pash.db. If it is not the file this vault was read from, throw ConflictError and save nothing.
     * 2. Seal the vault with a new nonce and generation.
     * 3. Copy the old file to pash.db.bak. A failure here only fills SaveResult::backupError.
     * 4. Replace pash.db. This is the commit point: the in-memory header changes only after it.
     * 5. Remove stale temporary files left by crashes.
     *
     * A crash between 3 and 4 leaves pash.db.bak equal to pash.db, which is harmless.
     * @throws ConflictError If the file changed on disk or disappeared. InvalidOperation If the vault is too large
     * (256 MiB of XML). IoError
     */
    [[nodiscard]] SaveResult Save(const FileLock& exclusive, UnlockedVault& vault) const;

    /**
     * @brief Re-encrypt under a new password with a new salt, optionally with new KDF parameters (`--rehash`).
     * @details The old pash.db.bak is deleted afterwards, so no backup is left under the old, possibly leaked password;
     * a failure to delete it is reported in SaveResult::backupError. Copies in git history are out of reach. The
     * in-memory vault changes only after the new file is in place.
     * @throws ConflictError, InvalidValue (KDF parameters), InvalidOperation, IoError
     */
    [[nodiscard]] SaveResult ChangePassword(const FileLock& exclusive, UnlockedVault& vault,
                                            const algo::SecureString& newPassword,
                                            std::optional<algo::KdfParams> kdf = std::nullopt) const;

    /**
     * @brief Remove pash.db and pash.db.bak, under the exclusive lock, so that late arrivals see NotFound. The
     * directory, the lock file and anything else in the directory are left to the caller.
     * @throws IoError
     */
    void Destroy(const FileLock& exclusive) const;

private:
    void CheckLock(const FileLock& lock, bool exclusive) const;
    void RemoveStaleTemporaries() const noexcept;

    std::filesystem::path _directory;
};

} // namespace pash::core
