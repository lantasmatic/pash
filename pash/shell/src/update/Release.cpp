#include "update/Release.h"

#include "BuildConfig.h"
#include "update/Package.h"

#include <pash/console/Secret.h>
#include <pash/console/Text.h>
#include <pash/core/Files.h>
#include <pash/sdk/Error.h>
#include <pash/sdk/Version.h>

#include <nlohmann/json.hpp>
#include <optional/monocypher-ed25519.h>
#include <picosha2.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

namespace pash::update
{

namespace platform = shell::platform;

const char kDownloadHint[] = "manual downloads: https://github.com/" PASH_GITHUB_REPOSITORY "/releases/latest";

namespace
{

constexpr std::size_t kMiB = 1024 * 1024;

struct OutputBuffer final : console::SecretSink
{
    std::string text;

    void Append(std::string_view data) override
    {
        text.append(data);
    }

    void Truncate(std::size_t size) noexcept override
    {
        text.resize(size);
    }

    void Clear() noexcept override
    {
        text.clear();
    }

    std::string_view View() const noexcept override
    {
        return text;
    }
};

std::string Capture(const platform::Spawner& spawn, std::vector<std::string> argv, std::size_t limit)
{
    OutputBuffer buffer;
    platform::SpawnSpec spec;
    spec.argv = std::move(argv);
    spec.output = &buffer;
    spec.maxOutput = limit;
    spec.stderrMode = platform::ChildStream::Null;
    spec.foreground = true;
    spec.unsetEnvironment = { "TAR_OPTIONS", "TAPE", "GZIP" };
    const platform::SpawnResult result = spawn(spec);
    if (result.interrupted)
    {
        throw sdk::Error(sdk::ExitCode::Interrupted, "update interrupted");
    }
    Require(!result.outputTruncated, "update response exceeds size limit");
    if (result.exitCode != 0)
    {
        if (spec.argv.front() == "curl")
        {
            Require(result.exitCode != 22,
                    "GitHub rejected the request (check release availability or API rate limit)");
            Require(result.exitCode != 28, "GitHub request timed out");
            throw sdk::Error(sdk::ExitCode::Error,
                             "cannot download from GitHub (curl code " + std::to_string(result.exitCode) +
                                 "); check your connection",
                             kDownloadHint);
        }
        throw sdk::Error(sdk::ExitCode::Error, "cannot read release archive with tar", kDownloadHint);
    }
    return std::move(buffer.text);
}

std::string Fetch(const platform::Spawner& spawn, const std::string& url, std::size_t limit)
{
    std::vector<std::string> arguments = { "curl",
                                           "-q",
                                           "--silent",
                                           "--fail",
                                           "--location",
                                           "--max-redirs",
                                           "5",
                                           "--proto",
                                           "=https",
                                           "--proto-redir",
                                           "=https",
                                           "--connect-timeout",
                                           "10",
                                           "--max-time",
                                           limit > kMiB ? "300" : "30",
                                           "--max-filesize",
                                           std::to_string(limit),
                                           "--user-agent",
                                           "pash-updater",
                                           "--",
                                           url };
    return Capture(spawn, std::move(arguments), limit);
}

nlohmann::json Parse(std::string_view text)
{
    nlohmann::json value = nlohmann::json::parse(
        text,
        [](int depth, auto, auto&) {
            Require(depth < 32, "excessive JSON nesting");
            return true;
        },
        false);
    Require(value.is_object(), "invalid release metadata");
    return value;
}

std::string ReadLocal(const std::filesystem::path& path, std::size_t limit)
{
    const auto bytes = core::ReadFile(path, limit);
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void Verify(const std::string& manifest, const std::string& signature, std::string_view key)
{
    std::array<std::uint8_t, 32> bytes{};
    Require(key.size() == 64 && signature.size() == 64, "invalid release key or signature");
    for (std::uint8_t& byte : bytes)
    {
        const auto [end, error] = std::from_chars(key.data(), key.data() + 2, byte, 16);
        Require(error == std::errc{} && end == key.data() + 2, "invalid release key");
        key.remove_prefix(2);
    }
    Require(crypto_ed25519_check(reinterpret_cast<const std::uint8_t*>(signature.data()), bytes.data(),
                                 reinterpret_cast<const std::uint8_t*>(manifest.data()), manifest.size()) == 0,
            "release signature verification failed");
}

// Only read named members to stdout. tar never chooses a destination path.
void Extract(const platform::Spawner& spawn, const std::filesystem::path& archive, const std::string& package,
             const nlohmann::json& files)
{
    const std::u8string path = archive.u8string();
    const std::string archivePath(path.begin(), path.end());
    const std::string prefix = package + "/";
    std::istringstream names(Capture(spawn, { "tar", "-tf", archivePath }, kMiB));
    std::istringstream types(Capture(spawn, { "tar", "-tvf", archivePath }, kMiB));
    std::set<std::string> seen;
    for (std::string name, info; std::getline(names, name);)
    {
        Require(bool(std::getline(types, info)) && !info.empty(), "invalid archive listing");
        if (name.ends_with('\r'))
        {
            name.pop_back();
        }
        if (info.front() == 'd' && (name == prefix || name == prefix + "plugins/"))
        {
            continue;
        }
        Require(info.front() == '-' && name.starts_with(prefix), "unsafe release archive");
        const std::string relative = name.substr(prefix.size());
        Require(IsPackageFile(relative) && files.contains(relative), "unexpected archive member");
        const bool inserted = seen.insert(relative).second;
        Require(inserted, "unexpected archive member");
    }
    Require(seen.size() == files.size() && seen.contains(kInventoryFile), "incomplete release archive");
    const std::filesystem::path stage = archive.parent_path() / "new";
    std::filesystem::create_directories(stage / "plugins");
    std::size_t remaining = 256 * kMiB;
    for (const std::string& name : seen)
    {
        const std::string bytes = Capture(spawn, { "tar", "-xOf", archivePath, prefix + name }, remaining);
        remaining -= bytes.size();
        Require(files.at(name) == picosha2::hash256_hex_string(bytes), "release file checksum mismatch");
        WriteFile(stage / name, bytes);
#ifdef PASH_PLATFORM_POSIX
        if (name == kExecutable || name == kUpdater)
        {
            std::filesystem::permissions(stage / name, std::filesystem::perms::owner_exec,
                                         std::filesystem::perm_options::add);
        }
#endif
    }
    const Inventory contents = ReadInventory(stage / kInventoryFile);
    Require(contents.package == package && contents.files.size() == seen.size(), "incorrect package inventory");
    for (const auto& [name, digest] : contents.files)
    {
        Require(seen.contains(name) && (name == kInventoryFile || files.at(name) == digest),
                "release inventory mismatch");
    }
}

} // namespace

void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw sdk::Error(sdk::ExitCode::Error, message, kDownloadHint);
    }
}

Version ParseVersion(std::string_view text)
{
    Version result{};
    for (std::size_t i = 0; i < result.size(); ++i)
    {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result[i]);
        Require(error == std::errc{} && (end - text.data() == 1 || text.front() != '0'), "invalid stable version");
        text.remove_prefix(end - text.data());
        if (i + 1 < result.size())
        {
            Require(text.starts_with('.'), "invalid stable version");
            text.remove_prefix(1);
        }
    }
    Require(text.empty(), "invalid stable version");
    return result;
}

Release ParseRelease(std::string_view json)
{
    nlohmann::json data = Parse(json);
    Require(data["draft"] == false && data["prerelease"] == false && data["tag_name"].is_string() &&
                data["assets"].is_array(),
            "expected a stable GitHub release");
    Release release;
    const std::string tag = data["tag_name"].get<std::string>();
    Require(tag.starts_with('v'), "invalid release tag");
    release.version = tag.substr(1);
    ParseVersion(release.version);
    if (data["body"].is_string())
    {
        release.notes = data["body"].get<std::string>();
    }
    if (data["name"].is_string())
    {
        const std::string title = data["name"].get<std::string>();
        if (!title.empty() && title != "pash " + release.version && title != tag)
        {
            release.notes = title + "\n" + release.notes;
        }
    }
    std::erase(release.notes, '\r');
    for (nlohmann::json& asset : data["assets"])
    {
        if (asset.is_object() && asset["name"].is_string())
        {
            release.assets.insert(asset["name"].get<std::string>());
        }
    }
    return release;
}

Release Latest(const platform::Spawner& spawn)
{
    return ParseRelease(Fetch(spawn, "https://api.github.com/repos/" PASH_GITHUB_REPOSITORY "/releases/latest", kMiB));
}

Release Local(const std::filesystem::path& directory)
{
    Require(!directory.empty(), "missing local update directory");
    auto data = Parse(ReadLocal(directory / "pash-update.json", kMiB));
    Require(data["version"].is_string() && data["packages"].is_object(), "invalid local release manifest");
    Release release;
    release.localDir = directory;
    release.version = data["version"].get<std::string>();
    ParseVersion(release.version);
    const std::string archive = "pash-" + release.version + "-" PASH_UPDATE_TARGET + kArchiveExtension;
    Require(data["packages"].contains(archive) && std::filesystem::is_regular_file(directory / archive),
            "missing local package for " PASH_UPDATE_TARGET);
    return release;
}

void Stage(const Release& release, const std::filesystem::path& work, const platform::Spawner& spawn,
           std::string_view publicKey)
{
    const std::string package = "pash-" + release.version + "-" PASH_UPDATE_TARGET;
    const std::string archive = package + kArchiveExtension;
    const auto readAsset = [&](const std::string& name, std::size_t limit) {
        if (!release.localDir.empty())
        {
            return ReadLocal(release.localDir / name, limit);
        }
        Require(release.assets.contains(name), "release is missing " + name);
        return Fetch(spawn,
                     "https://github.com/" PASH_GITHUB_REPOSITORY "/releases/download/v" + release.version + "/" + name,
                     limit);
    };

    const std::string manifest = readAsset("pash-update.json", kMiB);
    if (release.localDir.empty())
    {
        Verify(manifest, readAsset("pash-update.sig", 64), publicKey);
    }
    else
    {
        Require(publicKey.empty() && std::string_view(PASH_UPDATE_LAYOUT) == "portable",
                "unsigned local updates require a portable build without a release key");
    }

    nlohmann::json data = Parse(manifest);
    Require(data["version"] == release.version && data["packages"].is_object(), "wrong release manifest");
    nlohmann::json& entry = data["packages"][archive];
    Require(entry.is_object() && entry["files"].is_object() && entry["size"].is_number_unsigned(),
            "missing release package");
    const std::uint64_t size = entry["size"].get<std::uint64_t>();
    Require(size > 0 && size <= 128 * kMiB, "invalid package size");

    const std::string bytes = readAsset(archive, static_cast<std::size_t>(size));
    Require(bytes.size() == size && entry["sha256"] == picosha2::hash256_hex_string(bytes),
            "package checksum mismatch");
    WriteFile(work / archive, bytes);
    Extract(spawn, work / archive, package, entry["files"]);
}

std::filesystem::path CopyUpdater(const std::filesystem::path& root)
{
    const auto work = root / kWorkDirectory;
    const std::filesystem::path original = root / kUpdater;
    const std::filesystem::path copy = work / kUpdater;
    const auto status = PackageStatus(original);
    Require(std::filesystem::is_regular_file(status) || status.type() == std::filesystem::file_type::not_found,
            "unsafe installed update helper");
    auto digest = ReadInventory(root / kInventoryFile).files.at(kUpdater);
    bool installed = std::filesystem::is_regular_file(status) && MatchesDigest(original, digest);
#ifdef PASH_PLATFORM_POSIX
    installed =
        installed && (status.permissions() & std::filesystem::perms::owner_exec) != std::filesystem::perms::none;
#endif
    if (!installed)
    {
        Require(std::filesystem::is_regular_file(PackageStatus(work / "new" / kUpdater)),
                "unsafe staged update helper");
        digest = ReadInventory(work / "new" / kInventoryFile).files.at(kUpdater);
    }
    std::filesystem::copy_file(installed ? original : work / "new" / kUpdater, copy);
    Require(MatchesDigest(copy, digest), "update helper checksum mismatch");

    return copy;
}

void CleanupUpdate(const std::filesystem::path& root, std::ostream& err)
{
    const std::filesystem::path work = root / kWorkDirectory;
    const std::filesystem::path finished = work / kFinishedFile;
    try
    {
        if (!std::filesystem::is_directory(std::filesystem::symlink_status(work)) ||
            !std::filesystem::is_regular_file(std::filesystem::symlink_status(finished)))
        {
            return;
        }
        // A journal, backups or any other unexpected entries must be left alone for recovery.
        for (const auto& entry : std::filesystem::directory_iterator(work))
        {
            const auto name = entry.path().filename();
            if ((name != kUpdater && name != kFinishedFile) ||
                !std::filesystem::is_regular_file(entry.symlink_status()))
            {
                return;
            }
        }

        const auto size = std::filesystem::file_size(finished);
        if (size == 0 || size > 65536)
        {
            return;
        }
        std::string message(static_cast<std::size_t>(size), '\0');
        std::ifstream input(finished, std::ios::binary);
        if (!input.read(message.data(), static_cast<std::streamsize>(size)) || message.back() != '\n')
        {
            return;
        }
        input.close();
        message.pop_back();
        if (message == "Successfully updated pash to " PASH_VERSION ".")
        {
            // use the success message as-is
        }
        else if (message != "Restored previous pash installation." && !message.starts_with("Update failed: "))
        {
            return;
        }

        // Leave the marker for a later launch if Windows still has the helper locked.
        std::filesystem::remove(work / kUpdater);
        if (std::filesystem::remove(finished))
        {
            err << console::EscapeControls(message) << "\n\n";
            std::filesystem::remove(work);
        }
    }
    catch (const std::filesystem::filesystem_error&)
    {
        // Cleanup is best effort and must never stop the requested command.
    }
}

} // namespace pash::update
