// profile list|create|info|delete|rename|passwd|use (ARCHITECTURE.md §6.5, §12.1).

#include "ContextImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/algo/Kdf.h>
#include <pash/algo/SecureString.h>
#include <pash/console/Progress.h>
#include <pash/console/Style.h>
#include <pash/core/Error.h>
#include <pash/core/FileLock.h>
#include <pash/core/VaultStore.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

std::string Quote(std::string_view name)
{
    return "'" + std::string(name) + "'";
}

void Warn(sdk::Context& ctx, std::string_view message)
{
    ctx.GetConsole().Err() << console::Styled{ "pash: profile: warning:", console::styles::Warning } << ' ' << message
                           << '\n';
}

/**
 * @brief A spinner while slow work (deriving a key) runs, drawn only when stderr is a terminal.
 */
class Working
{
public:
    Working(console::Console& console, std::string message)
    {
        if (console.ErrIsTerminal())
        {
            _spinner.emplace(console, std::move(message));
        }
    }

    void Done()
    {
        if (_spinner)
        {
            _spinner->Stop();
        }
    }

private:
    std::optional<console::Spinner> _spinner;
};

std::string FormatSize(std::uintmax_t bytes)
{
    if (bytes < 10 * 1024)
    {
        return std::to_string(bytes) + " bytes";
    }
    return std::to_string((bytes + 512) / 1024) + " KiB";
}

std::string TwoDigits(unsigned value)
{
    return (value < 10 ? "0" : "") + std::to_string(value);
}

/**
 * @brief A file time as "2026-11-24 13:05 UTC". UTC keeps it independent of the time zone and the platform.
 */
std::string FormatTime(std::filesystem::file_time_type time)
{
    using namespace std::chrono;
    const auto system =
        time_point_cast<minutes>(system_clock::now() + (time - std::filesystem::file_time_type::clock::now()));
    const sys_days day = floor<days>(system);
    const year_month_day date(day);
    const hh_mm_ss<minutes> clock(system - day);
    return std::to_string(static_cast<int>(date.year())) + "-" + TwoDigits(static_cast<unsigned>(date.month())) + "-" +
           TwoDigits(static_cast<unsigned>(date.day())) + " " +
           TwoDigits(static_cast<unsigned>(clock.hours().count())) + ":" +
           TwoDigits(static_cast<unsigned>(clock.minutes().count())) + " UTC";
}

std::string FormatKdf(const algo::KdfParams& kdf)
{
    const std::string memory = kdf.memoryKiB % 1024 == 0 ? std::to_string(kdf.memoryKiB / 1024) + " MiB"
                                                         : std::to_string(kdf.memoryKiB) + " KiB";
    return "Argon2id, " + memory + ", " + std::to_string(kdf.passes) + (kdf.passes == 1 ? " pass, " : " passes, ") +
           std::to_string(kdf.lanes) + (kdf.lanes == 1 ? " lane" : " lanes");
}

/**
 * @brief The profile, or the session's error with its hints (for a missing name, or a bad one).
 */
ProfileEntry Existing(Shell& shell, std::string_view name)
{
    ProfileStore::ValidateName(name);
    if (auto entry = shell.Profiles().Find(name))
    {
        return std::move(*entry);
    }
    (void)shell.GetSession().RequireProfile(name); // throws, with "did you mean" and the list of profiles
    throw core::NotFound("no profile named " + Quote(name));
}

void WarnIfDefault(sdk::Context& ctx, Shell& shell, std::string_view name, std::string_view what)
{
    if (shell.Settings().defaultProfile == name)
    {
        Warn(ctx, ".pash.conf still names " + Quote(name) + " as default-profile; " + std::string(what));
    }
}

// ---------- list

ExitCode List(sdk::Context& ctx, Shell& shell)
{
    const std::vector<ProfileEntry> profiles = shell.Profiles().List();
    if (profiles.empty())
    {
        ctx.GetConsole().Err() << "pash: profile: there are no profiles yet\n"
                               << console::Styled{ "hint:", console::styles::Hint }
                               << " create one with 'pash profile create <name>'\n";
        return ExitCode::Ok;
    }

    std::optional<std::string> active;
    try
    {
        active = shell.GetSession().ResolveProfile();
    }
    catch (const sdk::Error&)
    {
        // Several profiles and no choice: none is marked.
    }

    std::size_t width = 0;
    for (const ProfileEntry& profile : profiles)
    {
        width = std::max(width, profile.name.size());
    }

    std::ostream& out = ctx.GetConsole().Out();
    for (const ProfileEntry& profile : profiles)
    {
        std::vector<std::string> notes;
        if (shell.Settings().defaultProfile == profile.name)
        {
            notes.emplace_back("default");
        }
        if (profile.state == ProfileState::Empty)
        {
            notes.emplace_back("no vault");
        }
        if (profile.state == ProfileState::Legacy)
        {
            notes.emplace_back("PassBashPro profile, see 'pash help import-legacy'");
        }

        out << (active == profile.name ? "* " : "  ");
        if (notes.empty())
        {
            out << profile.name << '\n';
            continue;
        }
        out << std::left << std::setw(static_cast<int>(width)) << profile.name << "  (";
        for (std::size_t i = 0; i < notes.size(); ++i)
        {
            out << (i > 0 ? ", " : "") << notes[i];
        }
        out << ")\n";
    }
    return ExitCode::Ok;
}

// ---------- create

ExitCode Create(sdk::Context& ctx, Shell& shell, std::string_view name)
{
    const ProfileStore& profiles = shell.Profiles();
    ProfileStore::ValidateName(name);
    if (const auto existing = profiles.FindIgnoringCase(name))
    {
        throw core::AlreadyExists("a profile named " + Quote(existing->name) + " already exists");
    }

    // Asked before anything is created, so cancelling leaves nothing behind.
    algo::SecureString password = shell.Unlock().NewPassword(name);

    const std::filesystem::path directory = profiles.CreateDirectory(name);
    core::FileLock lock;
    try
    {
        const core::VaultStore store = profiles.StoreFor(name);
        lock = store.Lock(core::LockMode::Exclusive, shell.Unlock().LockTimeout());
        Working working(ctx.GetConsole(), "Creating profile " + Quote(name));
        const core::UnlockedVault vault = store.Create(lock, password);
        working.Done();
    }
    catch (...)
    {
        // No half-created profile: remove the directory again (after releasing its lock, for Windows).
        lock.Release();
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        throw;
    }
    password.Clear();
    Notice(ctx, "created profile " + Quote(name));
    return ExitCode::Ok;
}

// ---------- info

ExitCode Describe(sdk::Context& ctx, Shell& shell, std::optional<std::string_view> name)
{
    const std::string target = name ? std::string(*name) : shell.GetSession().ResolveProfile();
    const ProfileEntry profile = Existing(shell, target);

    std::ostream& out = ctx.GetConsole().Out();
    const auto row = [&](std::string_view label, const std::string& value) {
        out << std::left << std::setw(11) << label << value << '\n';
    };
    row("profile", profile.name);
    row("directory", profile.directory.string());

    std::error_code error;
    switch (profile.state)
    {
    case ProfileState::Ready: {
        const core::VaultInfo info = shell.Profiles().StoreFor(profile.name).Inspect();
        row("vault", FormatSize(info.size) + ", saved " + FormatTime(info.modified));
        row("key", FormatKdf(info.header.kdf));
        row("backup", info.hasBackup ? "yes" : "no");
        break;
    }
    case ProfileState::Empty:
        row("vault", "none");
        break;
    case ProfileState::Legacy:
        row("vault", "PassBashPro files, which pash cannot open; see 'pash help import-legacy'");
        break;
    }
    row("git", std::filesystem::exists(profile.directory / ".git", error) ? "yes" : "no");
    return ExitCode::Ok;
}

// ---------- delete

ExitCode Delete(sdk::Context& ctx, Shell& shell, std::string_view name)
{
    // The dispatcher has confirmed already (CommandFlag::Destructive from Flags()).
    const ProfileEntry profile = Existing(shell, name);
    SessionImpl& session = shell.GetSession();

    if (profile.state == ProfileState::Ready)
    {
        // Only someone who knows the password may delete the vault. Open() asks without holding the lock.
        const core::VaultStore store = shell.Profiles().StoreFor(profile.name);
        OpenedVault opened =
            shell.Unlock().Open(store, core::LockMode::Exclusive, profile.name, PasswordPurpose::Reauth);
        session.ForgetProfile(profile.name);
        // Under the exclusive lock, so that late arrivals see NotFound rather than half a vault (ARCHITECTURE.md §6.5).
        store.Destroy(opened.lock);
        opened.lock.Release(); // on Windows the directory cannot be removed while its lock file is open
    }
    else
    {
        session.ForgetProfile(profile.name);
    }

    shell.Profiles().RemoveDirectory(profile.name);
    Notice(ctx, "deleted profile " + Quote(profile.name));
    WarnIfDefault(ctx, shell, profile.name, "remove that line");
    return ExitCode::Ok;
}

// ---------- rename

ExitCode Rename(sdk::Context& ctx, Shell& shell, std::string_view from, std::string_view to)
{
    const ProfileEntry source = Existing(shell, from);
    ProfileStore::ValidateName(to);
    if (const auto clash = shell.Profiles().FindIgnoringCase(to); clash && clash->name != source.name)
    {
        throw core::AlreadyExists("a profile named " + Quote(clash->name) + " already exists");
    }

    if (source.state == ProfileState::Ready)
    {
        // Make sure no pash process is using it right now; released before the rename, which Windows needs.
        core::FileLock lock =
            shell.Profiles().StoreFor(source.name).Lock(core::LockMode::Exclusive, shell.Unlock().LockTimeout());
        lock.Release();
    }

    shell.Profiles().Rename(source.name, to);
    shell.GetSession().RenameProfile(source.name, to);
    Notice(ctx, "renamed profile " + Quote(source.name) + " to " + Quote(to));
    WarnIfDefault(ctx, shell, source.name, "change it to " + Quote(to));
    return ExitCode::Ok;
}

// ---------- passwd

constexpr const char* kPasswdHelp = "Change the master password of the current profile; asks for the current one first";

void DefinePasswd(sdk::ArgSpec& spec)
{
    spec.Flag("rehash", "--rehash", "Also derive the key with the current default cost");
}

ExitCode Passwd(sdk::Context& ctx, Shell& shell, bool rehash)
{
    SessionImpl& session = shell.GetSession();
    const ProfileEntry profile = session.RequireProfile(session.ResolveProfile());
    const core::VaultStore store = shell.Profiles().StoreFor(profile.name);
    UnlockChain& unlock = shell.Unlock();

    // 1. Prove it is the user: the current password, checked against the file (Reauth).
    OpenedVault opened = unlock.Open(store, core::LockMode::Exclusive, profile.name, PasswordPurpose::Reauth);
    opened.lock.Release(); // never hold a lock while the user types

    // 2. The new password, asked twice on a terminal.
    algo::SecureString password = unlock.NewPassword(profile.name);

    // 3. Re-encrypt under the exclusive lock, with whatever was saved meanwhile.
    core::FileLock lock = store.Lock(core::LockMode::Exclusive, unlock.LockTimeout());
    if (store.Refresh(lock, opened.vault) == core::RefreshResult::NeedsPassword)
    {
        throw sdk::Error(ExitCode::Busy, "the master password of " + Quote(profile.name) + " was changed meanwhile",
                         "run the command again");
    }
    const std::optional<algo::KdfParams> kdf =
        rehash ? std::optional<algo::KdfParams>(algo::KdfParams{}) : std::nullopt;
    Working working(ctx.GetConsole(), "Re-encrypting " + Quote(profile.name));
    const core::SaveResult saved = store.ChangePassword(lock, opened.vault, password, kdf);
    working.Done();
    password.Clear();
    lock.Release();

    if (!saved.backupError.empty())
    {
        Warn(ctx, "the old backup, which opens with the old password, could not be deleted: " + saved.backupError);
    }
    std::error_code error;
    if (std::filesystem::exists(profile.directory / ".git", error))
    {
        Warn(ctx, "copies of the vault in its git history still open with the old password");
    }
    session.AdoptVault(profile.name, std::move(opened.vault));
    Notice(ctx, "changed the master password of " + Quote(profile.name));
    return ExitCode::Ok;
}

} // namespace

ProfileCommand::ProfileCommand()
    : BuiltinCommand("profile", category::Profiles, "Manage profiles: list, create, info, delete, rename, passwd, use",
                     {})
{
}

void ProfileCommand::Define(sdk::ArgSpec& spec) const
{
    spec.RequireSubcommand();

    spec.Subcommand("list", "List the profiles; * marks the one commands use");

    spec.Subcommand("create", "Create a profile and set its master password")
        .Positional("name", "Name of the new profile: 1 to 32 letters, digits, '-' and '_'")
        .Kind(sdk::ValueKind::Profile)
        .Required();

    spec.Subcommand("info", "Show a profile's files and key settings, without unlocking it")
        .Positional("name", "Profile to describe (default: the current one)")
        .Kind(sdk::ValueKind::Profile);

    spec.Subcommand("delete", "Delete a profile with everything in its directory; asks for its master password")
        .Positional("name", "Profile to delete")
        .Kind(sdk::ValueKind::Profile)
        .Required();

    sdk::ArgSpec& rename = spec.Subcommand("rename", "Rename a profile");
    rename.Positional("old", "Profile to rename").Kind(sdk::ValueKind::Profile).Required();
    rename.Positional("new", "Its new name").Placeholder("NEW").Required();

    DefinePasswd(spec.Subcommand("passwd", kPasswdHelp));

    spec.Subcommand("use", "Switch the interactive shell to another profile")
        .Positional("name", "Profile to switch to")
        .Kind(sdk::ValueKind::Profile)
        .Required();
}

std::uint32_t ProfileCommand::Flags(const sdk::Arguments& args) const
{
    const std::string_view subcommand = args.Subcommand();
    if (subcommand == "delete")
    {
        return sdk::CommandFlag::Destructive;
    }
    if (subcommand == "use")
    {
        return sdk::CommandFlag::ReplOnly;
    }
    return sdk::CommandFlag::None;
}

ExitCode ProfileCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    Shell& shell = ContextImpl::From(ctx).GetShell();
    const std::string_view subcommand = args.Subcommand();
    if (subcommand == "list")
    {
        return List(ctx, shell);
    }
    if (subcommand == "create")
    {
        return Create(ctx, shell, *args.Get("name"));
    }
    if (subcommand == "info")
    {
        return Describe(ctx, shell, args.Get("name"));
    }
    if (subcommand == "delete")
    {
        return Delete(ctx, shell, *args.Get("name"));
    }
    if (subcommand == "rename")
    {
        return Rename(ctx, shell, *args.Get("old"), *args.Get("new"));
    }
    if (subcommand == "passwd")
    {
        return Passwd(ctx, shell, args.Flag("rehash"));
    }
    if (subcommand == "use")
    {
        shell.GetSession().UseProfile(*args.Get("name"));
        return ExitCode::Ok;
    }
    throw std::logic_error("profile: unknown subcommand");
}

} // namespace pash::shell::builtins

namespace pash::shell::builtins
{

// ---------- passwd

// Reauth, so `help` shows that it always asks for the current password. It asks itself: at None, Ensure() skips it.
PasswdCommand::PasswdCommand()
    : BuiltinCommand("passwd", category::Profiles, kPasswdHelp, {}, sdk::Access::None, sdk::CommandFlag::Reauth)
{
}

void PasswdCommand::Define(sdk::ArgSpec& spec) const
{
    DefinePasswd(spec);
}

sdk::ExitCode PasswdCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    return Passwd(ctx, ContextImpl::From(ctx).GetShell(), args.Flag("rehash"));
}

} // namespace pash::shell::builtins
