// update: check GitHub for a stable release and offer to install it (ARCHITECTURE.md §13).

#include "BuildConfig.h"
#include "ContextImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"
#include "platform/Platform.h"
#include "update/Package.h"
#include "update/Release.h"
#include "update/ReleaseNotes.h"

#include <pash/console/Progress.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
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
 * @brief Only a release with a matching inventory and embedded verification key can update itself.
 */
bool CanUpdate(const std::filesystem::path& root)
{
    const std::filesystem::path inventory = root / update::kInventoryFile;
    return std::string_view(PASH_UPDATE_LAYOUT) == "portable" && !std::string_view(PASH_UPDATE_KEY).empty() &&
           std::filesystem::is_regular_file(std::filesystem::symlink_status(inventory)) &&
           update::ReadInventory(inventory).package == "pash-" PASH_VERSION "-" PASH_UPDATE_TARGET;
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
#ifdef PASH_PLATFORM_WINDOWS
    // The previous helper could not unlink itself while running.
    if (std::filesystem::is_directory(std::filesystem::symlink_status(work)) &&
        std::filesystem::is_regular_file(std::filesystem::symlink_status(work / "finished")))
    {
        std::filesystem::remove(work / update::kUpdater);
        std::filesystem::remove(work / "finished");
        std::filesystem::remove(work);
    }
#endif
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
                 const std::filesystem::path& root, const std::string& url)
{
    const std::filesystem::path work = root / update::kWorkDirectory;
    CreateWorkDirectory(work, url);

    platform::SpawnResult result;
    try
    {
        console::Spinner progress(ctx.GetConsole(), "Downloading and verifying pash " + release.version + "...");
        update::Stage(release, work, spawn, PASH_UPDATE_KEY);
        progress.Stop();

        const platform::SpawnSpec spec = PrepareUpdater(root, work, release.version);
        Notice(ctx, "Installing update...");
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
    if (result.exitCode != 0)
    {
        return ExitCode::Error;
    }
#ifdef PASH_PLATFORM_WINDOWS
    ctx.GetConsole().Out() << "Installation pending until pash exits. Check .pash-update/finished for the result.\n";
#endif
    return ExitCode::Ok;
}

ExitCode OfferUpdate(sdk::Context& ctx, const platform::Spawner& spawn, const update::Release& release,
                     const std::string& url)
{
    try
    {
        const std::filesystem::path root = platform::ExecutablePath().parent_path();
        if (!CanUpdate(root))
        {
            ctx.GetConsole().Out() << "Only official portable releases can self-update. Checkout the repo to perform "
                                      "manual upgrade from source.\n";
            return ExitCode::Ok;
        }
        CheckAssets(release, url);
        if (!ctx.Confirm("Upgrade to pash " + release.version + "?"))
        {
            return ExitCode::Ok;
        }
        return Install(ctx, spawn, release, root, url);
    }
    catch (const std::system_error& e)
    {
        throw sdk::Error(ExitCode::Error, console::EscapeControls(e.what()), "manual downloads: " + url);
    }
}

} // namespace

UpdateCommand::UpdateCommand()
    : BuiltinCommand("update", category::Shell, "Check for a new stable release and offer to install it", {})
{
}

void UpdateCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Flag("check", "--check", "Only show available updates");
}

ExitCode UpdateCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    ContextImpl& context = ContextImpl::From(ctx);
    const platform::Spawner spawn = context.GetShell().Spawner();
    std::ostream& out = ctx.GetConsole().Out();

    Notice(ctx, "Checking for updates...");
    const update::Release release = update::Latest(spawn);
    if (update::ParseVersion(release.version) <= update::ParseVersion(PASH_VERSION))
    {
        out << "pash " PASH_VERSION " is up to date.\n";
        return ExitCode::Ok;
    }

    const std::string url = "https://github.com/" PASH_GITHUB_REPOSITORY "/releases/tag/v" + release.version;
    out << "Update available: pash " PASH_VERSION " -> " << release.version;
    out << "\n\nCheckout " << url << " for details.";

    out << "\n\nRelease notes:\n\n";
    update::RenderReleaseNotes(out, release.notes);
    out << "\n\n" << std::flush;

    if (args.Flag("check"))
    {
        return ExitCode::Ok;
    }
    if (context.Mode().Interactive())
    {
        out << "Run 'pash update' outside the interactive shell to install.\n";
        return ExitCode::Ok;
    }

    return OfferUpdate(ctx, spawn, release, url);
}

} // namespace pash::shell::builtins
