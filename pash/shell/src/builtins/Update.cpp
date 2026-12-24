// update: check GitHub or a local test directory and offer to install it (ARCHITECTURE.md §13).

#include "BuildConfig.h"
#include "ContextImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"
#include "platform/Platform.h"
#include "update/Package.h"
#include "update/Release.h"
#include "update/ReleaseNotes.h"

#include <pash/sdk/sdk.h>

#include <filesystem>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

/**
 * @brief Local test packages and signed releases must both match their installed inventory.
 */
bool CanUpdate(const std::filesystem::path& root)
{
    if (std::string_view(PASH_UPDATE_LAYOUT) != "portable")
    {
        return false;
    }

    const std::filesystem::path inventory = root / update::kInventoryFile;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(inventory)))
    {
        return false;
    }

    return update::ReadInventory(inventory).package == "pash-" PASH_VERSION "-" PASH_UPDATE_TARGET;
}

std::string UpdateKey(bool local)
{
    if (local)
    {
        if (!std::string_view(PASH_UPDATE_KEY).empty())
        {
            throw sdk::Error(ExitCode::Error,
                             "builds with an embedded release key cannot install unsigned local updates");
        }
        return {};
    }
    if (!std::string_view(PASH_UPDATE_KEY).empty())
    {
        return PASH_UPDATE_KEY;
    }

    const auto key = platform::GetEnvironment("PASH_UPDATE_PUBLIC_KEY");
    if (!key || key->size() != 64 || key->find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
    {
        throw sdk::Error(ExitCode::Error, "GitHub updates require a release verification key",
                         "set PASH_UPDATE_PUBLIC_KEY to the trusted 64-digit hexadecimal release public key");
    }
    return *key;
}

void CheckAssets(const update::Release& release, const std::string& url)
{
    const std::string package = "pash-" + release.version + "-" PASH_UPDATE_TARGET;
    if (!release.assets.contains(package + update::kArchiveExtension) || !release.assets.contains("pash-update.json") ||
        !release.assets.contains("pash-update.sig"))
    {
        throw sdk::Error(ExitCode::Error, "no signed package available for " PASH_UPDATE_TARGET, "see " + url);
    }
}

/**
 * @brief Creating the staging directory also locks the installation against concurrent updates.
 */
void CreateWorkDirectory(const std::filesystem::path& work, const std::string& url)
{
    try
    {
        if (!platform::CreatePrivateDirectory(work))
        {
            throw sdk::Error(ExitCode::Busy, "update already running or interrupted",
                             "see the recovery instructions in README.md");
        }
    }
    catch (const core::IoError&)
    {
        throw sdk::Error(ExitCode::Error, "cannot create the update directory",
                         "check installation permissions or upgrade manually from " + url);
    }
}

/**
 * @brief Run a verified copy of the installed updater so it can replace its own original.
 */
platform::SpawnSpec PrepareUpdater(const std::filesystem::path& root, const std::filesystem::path& work,
                                   const std::string& version)
{
    const std::filesystem::path original = root / update::kUpdater;
    const std::filesystem::path copy = work / update::kUpdater;
    update::Require(std::filesystem::is_regular_file(std::filesystem::symlink_status(original)),
                    "missing installed update helper");
    std::filesystem::copy_file(original, copy);
    const update::Inventory inventory = update::ReadInventory(root / update::kInventoryFile);
    update::Require(update::MatchesDigest(copy, inventory.files.at(update::kUpdater)),
                    "installed update helper has been modified");

    const std::u8string path = copy.u8string();
    platform::SpawnSpec spec;
    spec.argv = { std::string(path.begin(), path.end()), "--install", version };
    spec.stdoutMode = platform::ChildStream::Inherit;
#ifdef PASH_PLATFORM_WINDOWS
    platform::DetachUpdater(spec);
#endif
    return spec;
}

ExitCode Install(sdk::Context& ctx, const platform::Spawner& spawn, const update::Release& release,
                 const std::filesystem::path& root, const std::string& url, std::string_view publicKey)
{
    const std::filesystem::path work = root / update::kWorkDirectory;
    CreateWorkDirectory(work, url);

    platform::SpawnResult result;
    try
    {
        {
            const char* action = release.localDir.empty() ? "Downloading and verifying pash " : "Checking local pash ";
            console::Spinner progress(ctx.GetConsole(), action + release.version + "...");
            update::Stage(release, work, spawn, publicKey);
        }

        Notice(ctx, "Installing pash " + release.version + ", this may take a few seconds...");
        const platform::SpawnSpec spec = PrepareUpdater(root, work, release.version);
        result = spawn(spec);
    }
    catch (...)
    {
        // Once the updater starts moving files, it needs the journal and backups for recovery.
        if (!std::filesystem::exists(work / "journal"))
        {
            platform::RemoveTree(work);
        }
        throw;
    }
    return result.exitCode == 0 ? ExitCode::Ok : ExitCode::Error;
}

ExitCode OfferUpdate(sdk::Context& ctx, const sdk::Arguments& args, const platform::Spawner& spawn,
                     const update::Release& release, const std::string& url)
{
    if (args.Flag("check"))
    {
        return ExitCode::Ok;
    }
    if (ContextImpl::From(ctx).Mode().Interactive())
    {
        ctx.GetConsole().Out() << (release.localDir.empty()
                                       ? "Run 'pash update' outside the interactive shell to install.\n"
                                       : "Run 'pash update --local DIR' outside the interactive shell to install.\n");
        return ExitCode::Ok;
    }

    try
    {
        const std::filesystem::path root = platform::ExecutablePath().parent_path();
        const bool local = !release.localDir.empty();
        if (!CanUpdate(root))
        {
            if (local)
            {
                throw sdk::Error(ExitCode::Error, "local updates require a portable build with a matching inventory");
            }
            ctx.GetConsole().Out() << "Self-update requires a portable installation with a matching inventory.\n";
            return ExitCode::Ok;
        }
        const std::string publicKey = UpdateKey(local);
        if (!local)
        {
            CheckAssets(release, url);
        }
        const char* action = local ? "Install unsigned local pash " : "Install pash ";
        if (!ctx.Confirm(action + release.version + "?"))
        {
            return ExitCode::Ok;
        }
        return Install(ctx, spawn, release, root, url, publicKey);
    }
    catch (const std::system_error& e)
    {
        throw sdk::Error(ExitCode::Error, console::EscapeControls(e.what()),
                         release.localDir.empty() ? "manual downloads: " + url
                                                  : "check the local installation permissions");
    }
}

} // namespace

UpdateCommand::UpdateCommand()
    : BuiltinCommand("update", category::Shell, "Check for a new stable release and offer to install it", {})
{
}

void UpdateCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Option("dir", "--local", "Test an unsigned update from a local release directory");
    spec.Flag("force", "--force", "Allow reinstalling the current version or installing an older version");
    spec.Flag("check", "--check", "Only show available updates");
}

ExitCode UpdateCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    ContextImpl& context = ContextImpl::From(ctx);
    const platform::Spawner spawn = context.GetShell().Spawner();
    std::ostream& out = ctx.GetConsole().Out();

    const auto dir = args.Get("dir");
    if (dir)
    {
        try
        {
            const auto release = update::Local(std::u8string(dir->begin(), dir->end()));
            if (!args.Flag("force") && update::ParseVersion(release.version) <= update::ParseVersion(PASH_VERSION))
            {
                throw sdk::Error(ExitCode::Error, "local package is not newer than pash " PASH_VERSION,
                                 "use --force to reinstall or downgrade");
            }
            const std::string path = console::EscapeControls(*dir);
            out << "Warning: unsigned local update from " << path << ". Only install packages you trust.\n"
                << "pash " PASH_VERSION " -> " << release.version << "\n"
                << std::flush;
            return OfferUpdate(ctx, args, spawn, release, path);
        }
        catch (const sdk::Error& error)
        {
            if (error.Hint() == update::kDownloadHint)
            {
                throw sdk::Error(error.Code(), error.what(),
                                 "check the local release directory and rebuild the package");
            }
            throw;
        }
    }

    console::Spinner progress(ctx.GetConsole(), "Checking for updates...");
    const update::Release release = update::Latest(spawn);
    progress.Stop();

    if (!args.Flag("force") && update::ParseVersion(release.version) <= update::ParseVersion(PASH_VERSION))
    {
        out << "pash " PASH_VERSION " is up to date.\n";
        return ExitCode::Ok;
    }

    const std::string url = "https://github.com/" PASH_GITHUB_REPOSITORY "/releases/tag/v" + release.version;
    out << "Update available: pash " PASH_VERSION " -> " << release.version;
    out << "\n\nCheckout " << console::LinkedText{ url } << " for details.";

    out << "\n\nRelease notes:\n\n";
    update::RenderReleaseNotes(out, release.notes);
    out << "\n\n" << std::flush;

    return OfferUpdate(ctx, args, spawn, release, url);
}

} // namespace pash::shell::builtins
