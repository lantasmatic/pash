/**
 * @file ProfileStore.h
 * @brief The profiles under `<PASH_HOME>/vault/`, one directory each (ARCHITECTURE.md §10, §11.1).
 */

#pragma once

#include <pash/core/VaultStore.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief What a profile directory holds.
 */
enum class ProfileState : std::uint8_t
{
    Ready,  ///< pash.db exists.
    Empty,  ///< No vault yet, for example while a git clone is being set up, or after a failed create.
    Legacy, ///< PassBashPro's `config` and `data` files: pash cannot open it (ARCHITECTURE.md §6.8).
};

struct ProfileEntry
{
    std::string name;
    std::filesystem::path directory;
    ProfileState state = ProfileState::Empty;
};

/**
 * @brief Maps profile names to directories. Knows nothing about passwords or locks: those are the caller's
 * (core::VaultStore, UnlockChain).
 * @details Names match `[A-Za-z0-9_-]{1,32}` and are unique ignoring case, because they are directory names and some
 * filesystems ignore case. Lookups are exact.
 */
class ProfileStore
{
public:
    static constexpr std::size_t kMaxNameLength = 32;

    /**
     * @param vaultRoot `<PASH_HOME>/vault`. Nothing is touched yet.
     */
    explicit ProfileStore(std::filesystem::path vaultRoot);

    static bool IsValidName(std::string_view name) noexcept;

    /**
     * @throws core::InvalidName If the name is not valid.
     */
    static void ValidateName(std::string_view name);

    const std::filesystem::path& Root() const noexcept;

    /**
     * @brief Every profile directory, sorted by name. Entries with invalid names and plain files are skipped.
     */
    std::vector<ProfileEntry> List() const;

    /**
     * @brief The profile with exactly this name.
     */
    std::optional<ProfileEntry> Find(std::string_view name) const;

    /**
     * @brief A profile whose name equals this one ignoring case, such as "Alice" for "alice".
     */
    std::optional<ProfileEntry> FindIgnoringCase(std::string_view name) const;

    std::filesystem::path DirectoryOf(std::string_view name) const;

    core::VaultStore StoreFor(std::string_view name) const;

    /**
     * @brief Create the directory of a new profile (and `vault/` itself), private to the user.
     * @throws core::InvalidName, core::AlreadyExists (also for a name that differs only in case), core::IoError
     */
    std::filesystem::path CreateDirectory(std::string_view name) const;

    /**
     * @brief An empty directory, private to the user, where a new profile is put together, such as by `git clone`.
     * @details Named `.pash-new-<name>-<random>` in `vault/`: List() never shows it, and nothing finds it as a
     * profile until Publish() moves it into place. It is on the same filesystem, so that is one rename.
     * @throws core::InvalidName, core::AlreadyExists (also for a name that differs only in case), core::IoError
     */
    std::filesystem::path CreateStaging(std::string_view name) const;

    /**
     * @brief Make a staging directory the profile `name`, if what it holds is a profile: `pash.db` must be a vault
     * file pash can read (core::VaultStore::Inspect()), not a link, and neither `pash.lock` nor `pash.db.bak` may be
     * there, since those are this device's and never come with a vault.
     * @details The name is checked again, as another profile may have taken it meanwhile. The rename is retried for a
     * while on Windows, where scanners briefly hold new files open.
     * @throws core::NotFound If there is no vault; core::FormatError If it is not one; core::AlreadyExists;
     * core::InvalidOperation for this device's files; core::IoError
     */
    ProfileEntry Publish(const std::filesystem::path& staging, std::string_view name) const;

    /**
     * @brief Rename a profile's directory. The caller makes sure no pash process holds its lock (on Windows a
     * directory with an open lock file cannot be renamed).
     * @details Changing only the case of a name is allowed.
     * @throws core::InvalidName, core::NotFound, core::AlreadyExists, core::IoError
     */
    void Rename(std::string_view from, std::string_view to) const;

    /**
     * @brief Remove a profile's directory and everything in it (its git history and archive too). The caller has
     * destroyed the vault under the exclusive lock and released the lock first (ARCHITECTURE.md §6.5).
     * @throws core::NotFound, core::IoError
     */
    void RemoveDirectory(std::string_view name) const;

    /**
     * @brief The names of every profile, comma-separated, for messages.
     */
    std::string NameList() const;

private:
    ProfileEntry Describe(std::string name) const;

    std::filesystem::path _root;
};

std::string_view ToString(ProfileState state) noexcept;

} // namespace pash::shell
