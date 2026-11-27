#include "ProfileStore.h"

#include "Paths.h"

#include "platform/Platform.h"

#include <pash/algo/Random.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <system_error>
#include <thread>
#include <utility>

namespace pash::shell
{

namespace
{

bool EqualIgnoringCase(std::string_view a, std::string_view b) noexcept
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string Quote(std::string_view name)
{
    return "'" + console::EscapeControls(name) + "'";
}

core::IoError Failure(const std::string& what, const std::filesystem::path& path, std::error_code error)
{
    return core::IoError("cannot " + what + " '" + path.string() + "'", error);
}

} // namespace

std::string_view ToString(ProfileState state) noexcept
{
    switch (state)
    {
    case ProfileState::Ready:
        return "ready";
    case ProfileState::Empty:
        return "no vault";
    case ProfileState::Legacy:
        return "PassBashPro profile";
    }
    return "unknown";
}

ProfileStore::ProfileStore(std::filesystem::path vaultRoot) : _root(std::move(vaultRoot))
{
}

bool ProfileStore::IsValidName(std::string_view name) noexcept
{
    return !name.empty() && name.size() <= kMaxNameLength && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

void ProfileStore::ValidateName(std::string_view name)
{
    if (!IsValidName(name))
    {
        throw core::InvalidName("invalid profile name " + Quote(name) + ": use 1 to 32 letters, digits, '-' and '_'");
    }
}

const std::filesystem::path& ProfileStore::Root() const noexcept
{
    return _root;
}

ProfileEntry ProfileStore::Describe(std::string name) const
{
    ProfileEntry entry;
    entry.directory = _root / name;
    entry.name = std::move(name);
    std::error_code error;
    if (std::filesystem::exists(entry.directory / core::VaultStore::kDatabaseName, error))
    {
        entry.state = ProfileState::Ready;
    }
    else if (std::filesystem::exists(entry.directory / "config", error) &&
             std::filesystem::exists(entry.directory / "data", error))
    {
        entry.state = ProfileState::Legacy;
    }
    return entry;
}

std::vector<ProfileEntry> ProfileStore::List() const
{
    std::vector<ProfileEntry> profiles;
    std::error_code error;
    for (const auto& item : std::filesystem::directory_iterator(_root, error))
    {
        std::error_code ignored;
        const std::string name = item.path().filename().string();
        if (IsValidName(name) && item.is_directory(ignored))
        {
            profiles.push_back(Describe(name));
        }
    }
    std::sort(profiles.begin(), profiles.end(),
              [](const ProfileEntry& a, const ProfileEntry& b) { return a.name < b.name; });
    return profiles;
}

std::optional<ProfileEntry> ProfileStore::Find(std::string_view name) const
{
    for (ProfileEntry& entry : List())
    {
        // Compared against the listing, not by probing the path: on a filesystem that ignores case, probing "Alice"
        // would find "alice" under the wrong name.
        if (entry.name == name)
        {
            return std::move(entry);
        }
    }
    return std::nullopt;
}

std::optional<ProfileEntry> ProfileStore::FindIgnoringCase(std::string_view name) const
{
    for (ProfileEntry& entry : List())
    {
        if (EqualIgnoringCase(entry.name, name))
        {
            return std::move(entry);
        }
    }
    return std::nullopt;
}

std::filesystem::path ProfileStore::DirectoryOf(std::string_view name) const
{
    return _root / std::string(name);
}

core::VaultStore ProfileStore::StoreFor(std::string_view name) const
{
    return core::VaultStore(DirectoryOf(name));
}

std::filesystem::path ProfileStore::CreateDirectory(std::string_view name) const
{
    ValidateName(name);
    if (const auto existing = FindIgnoringCase(name))
    {
        throw core::AlreadyExists("profile " + Quote(existing->name) + " already exists");
    }

    // The data home and vault/ are private too.
    CreatePrivateDirectories(_root);

    const std::filesystem::path directory = DirectoryOf(name);
    if (!platform::CreatePrivateDirectory(directory))
    {
        throw core::AlreadyExists("profile " + Quote(name) + " already exists");
    }
    return directory;
}

std::filesystem::path ProfileStore::CreateStaging(std::string_view name) const
{
    ValidateName(name);
    if (const auto existing = FindIgnoringCase(name))
    {
        throw core::AlreadyExists("profile " + Quote(existing->name) + " already exists");
    }
    CreatePrivateDirectories(_root);

    std::array<std::byte, 8> random{};
    algo::RandomBytes(random);
    std::string suffix;
    for (const std::byte b : random)
    {
        constexpr std::string_view kHex = "0123456789abcdef";
        suffix += kHex[static_cast<unsigned>(b) >> 4];
        suffix += kHex[static_cast<unsigned>(b) & 0x0f];
    }
    const std::filesystem::path staging = _root / (".pash-new-" + std::string(name) + "-" + suffix);
    if (!platform::CreatePrivateDirectory(staging))
    {
        throw core::AlreadyExists("the directory '" + staging.string() + "' is there already");
    }
    return staging;
}

ProfileEntry ProfileStore::Publish(const std::filesystem::path& staging, std::string_view name) const
{
    ValidateName(name);
    std::error_code error;
    const std::filesystem::path vault = staging / core::VaultStore::kDatabaseName;
    const std::filesystem::file_status status = std::filesystem::symlink_status(vault, error);
    if (!std::filesystem::exists(status))
    {
        throw core::NotFound("there is no vault to make profile " + Quote(name) + " of");
    }
    if (!std::filesystem::is_regular_file(status))
    {
        throw core::InvalidOperation("the vault of profile " + Quote(name) + " is not a plain file");
    }
    (void)core::VaultStore(staging).Inspect();
    for (const std::string_view own : { core::VaultStore::kLockName, core::VaultStore::kBackupName })
    {
        if (std::filesystem::exists(std::filesystem::symlink_status(staging / own, error)))
        {
            throw core::InvalidOperation("'" + std::string(own) + "' came with the vault of profile " + Quote(name) +
                                         ", but it belongs to the device a vault is on");
        }
    }
    if (const auto existing = FindIgnoringCase(name))
    {
        throw core::AlreadyExists("profile " + Quote(existing->name) + " already exists");
    }

    const std::filesystem::path target = DirectoryOf(name);
    error.clear();
    std::filesystem::rename(staging, target, error);
#ifdef PASH_PLATFORM_WINDOWS
    for (int attempt = 0; error && attempt < 20; ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        error.clear();
        std::filesystem::rename(staging, target, error);
    }
#endif
    if (error)
    {
        throw Failure("rename", staging, error);
    }
    return Describe(std::string(name));
}

void ProfileStore::Rename(std::string_view from, std::string_view to) const
{
    ValidateName(to);
    const auto source = Find(from);
    if (!source)
    {
        throw core::NotFound("no profile named " + Quote(from));
    }
    if (const auto clash = FindIgnoringCase(to); clash && clash->name != source->name)
    {
        throw core::AlreadyExists("profile " + Quote(clash->name) + " already exists");
    }
    if (source->name == to)
    {
        return;
    }

    const std::filesystem::path target = DirectoryOf(to);
    std::error_code error;
    if (EqualIgnoringCase(source->name, to))
    {
        // Only the case changes. Some filesystems treat both names as one file: go through a temporary name.
        const std::filesystem::path temporary = DirectoryOf(std::string(to) + ".renaming");
        std::filesystem::rename(source->directory, temporary, error);
        if (!error)
        {
            std::filesystem::rename(temporary, target, error);
        }
    }
    else
    {
        std::filesystem::rename(source->directory, target, error);
    }
    if (error)
    {
        throw Failure("rename", source->directory, error);
    }
}

void ProfileStore::RemoveDirectory(std::string_view name) const
{
    const auto profile = Find(name);
    if (!profile)
    {
        throw core::NotFound("no profile named " + Quote(name));
    }
    // A git clone has read-only files.
    platform::RemoveTree(profile->directory);
}

std::string ProfileStore::NameList() const
{
    std::string names;
    for (const ProfileEntry& entry : List())
    {
        if (!names.empty())
        {
            names += ", ";
        }
        names += entry.name;
    }
    return names;
}

} // namespace pash::shell
