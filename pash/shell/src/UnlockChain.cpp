#include "UnlockChain.h"

#include "Tokenizer.h"

#include <pash/console/ConsoleIO.h>
#include <pash/console/Progress.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <algorithm>
#include <exception>
#include <ostream>
#include <utility>

namespace pash::shell
{

namespace
{

std::string Quote(std::string_view profile)
{
    return "'" + console::EscapeControls(profile) + "'";
}

std::size_t CountCodepoints(std::string_view text) noexcept
{
    return static_cast<std::size_t>(
        std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

void StripLineBreak(algo::SecureString& text) noexcept
{
    if (!text.Empty() && text.View().back() == '\n')
    {
        text.Truncate(text.Size() - 1);
    }
    if (!text.Empty() && text.View().back() == '\r')
    {
        text.Truncate(text.Size() - 1);
    }
}

void Notice(console::Console& console, std::string_view message)
{
    console.Err() << console::Styled{ "pash:", console::styles::Warning } << ' ' << message << '\n';
}

} // namespace

// ---------- FdPasswordSource

FdPasswordSource::FdPasswordSource(int fd) noexcept : _fd(fd)
{
}

std::string FdPasswordSource::Describe() const
{
    return _fd == 0 ? "standard input" : "file descriptor " + std::to_string(_fd);
}

bool FdPasswordSource::Explicit() const noexcept
{
    return true;
}

bool FdPasswordSource::Supports(PasswordPurpose) const noexcept
{
    return true;
}

std::optional<algo::SecureString> FdPasswordSource::Take(const PasswordRequest&)
{
    algo::SecureString password;
    console::SecretSinkFor sink(password);
    if (!platform::ReadLineFromFd(_fd, sink))
    {
        return std::nullopt;
    }
    return password;
}

// ---------- CommandPasswordSource

CommandPasswordSource::CommandPasswordSource(std::string commandLine, console::Console& console, Spawner spawn)
    : _commandLine(std::move(commandLine)), _console(console), _spawn(std::move(spawn))
{
}

std::string CommandPasswordSource::Describe() const
{
    return "password-command";
}

bool CommandPasswordSource::Supports(PasswordPurpose purpose) const noexcept
{
    return purpose != PasswordPurpose::NewPassword;
}

void CommandPasswordSource::Warn(const std::string& message) const
{
    _console.Err() << console::Styled{ "pash: warning:", console::styles::Warning } << " password-command " << message
                   << '\n';
}

std::optional<algo::SecureString> CommandPasswordSource::Take(const PasswordRequest& request)
{
    platform::SpawnSpec spec;
    try
    {
        spec.argv = Tokenize(_commandLine);
    }
    catch (const sdk::Error& e)
    {
        Warn(std::string("cannot be split into words: ") + e.what());
        return std::nullopt;
    }
    if (spec.argv.empty())
    {
        return std::nullopt;
    }

    algo::SecureString password;
    console::SecretSinkFor sink(password);
    spec.environment.emplace_back("PASH_PROFILE", std::string(request.profile));
    spec.output = &sink;
    spec.stderrMode = platform::ChildStream::Inherit;
    spec.maxOutput = 64 * 1024;

    platform::SpawnResult result;
    try
    {
        result = _spawn(spec);
    }
    catch (const std::exception& e)
    {
        Warn(std::string("failed: ") + e.what());
        return std::nullopt;
    }
    if (result.exitCode != 0)
    {
        Warn("exited with status " + std::to_string(result.exitCode));
        return std::nullopt;
    }
    if (result.outputTruncated)
    {
        Warn("printed too much");
        return std::nullopt;
    }
    StripLineBreak(password);
    if (password.Empty())
    {
        Warn("printed no password");
        return std::nullopt;
    }
    return password;
}

// ---------- TerminalPasswordSource

TerminalPasswordSource::TerminalPasswordSource(console::Console& console) noexcept : _console(console)
{
}

std::string TerminalPasswordSource::Describe() const
{
    return "the terminal";
}

int TerminalPasswordSource::Attempts() const noexcept
{
    return 3;
}

bool TerminalPasswordSource::Supports(PasswordPurpose) const noexcept
{
    return true;
}

std::optional<algo::SecureString> TerminalPasswordSource::Take(const PasswordRequest& request)
{
    if (!_console.GetTerminal())
    {
        return std::nullopt;
    }
    algo::SecureString password;
    console::SecretSinkFor sink(password);
    const std::string profile = Quote(request.profile);
    switch (request.purpose)
    {
    case PasswordPurpose::Unlock:
        console::ReadSecret(_console, "Master password for " + profile + ": ", sink);
        break;
    case PasswordPurpose::Reauth:
        console::ReadSecret(_console, "Confirm the master password for " + profile + ": ", sink);
        break;
    case PasswordPurpose::Copy:
        console::ReadSecret(_console, "Master password of " + profile + " on " + std::string(request.origin) + ": ",
                            sink);
        break;
    case PasswordPurpose::NewPassword: {
        algo::SecureString repeated;
        console::SecretSinkFor scratch(repeated);
        console::ReadSecretConfirmed(_console, "New master password for " + profile + ": ",
                                     "Repeat the new master password: ", sink, scratch);
        break;
    }
    }
    return password;
}

// ---------- UnlockChain

namespace
{

/**
 * @brief Hand each password the sources give to `use` until one works, which is what opening a vault and a copy of
 * one share: an explicit source is the only one and fails at once, the terminal tries three times, and a source that
 * gives a wrong password is passed over with a notice.
 * @param subject The vault, for messages: "'alice'", or "'alice' on origin/main".
 * @param use Opens with the password; throws core::AuthError if it is wrong.
 */
template <class Use>
auto TryEach(console::Console& console, const std::vector<PasswordSource*>& sources, PasswordRequest request,
             const std::string& subject, Use&& use)
{
    std::string authFailure; // core's message for the last wrong password, if any
    for (PasswordSource* source : sources)
    {
        for (int attempt = 1; attempt <= source->Attempts(); ++attempt)
        {
            request.attempt = attempt;
            std::optional<algo::SecureString> password = source->Take(request);
            if (!password)
            {
                if (source->Explicit())
                {
                    throw sdk::Error(sdk::ExitCode::NeedsInteraction, "no password on " + source->Describe());
                }
                break;
            }
            try
            {
                return use(*password);
            }
            catch (const core::AuthError& e)
            {
                password->Clear();
                authFailure = e.what();
                if (source->Explicit() || source->Attempts() > 1)
                {
                    if (attempt < source->Attempts())
                    {
                        Notice(console, "wrong password, try again");
                        continue;
                    }
                    throw;
                }
                Notice(console, "the password from " + source->Describe() + " does not open " + subject);
                break;
            }
        }
    }

    if (!authFailure.empty())
    {
        throw core::AuthError(authFailure);
    }
    throw sdk::Error(sdk::ExitCode::NeedsInteraction,
                     "cannot ask for the master password of " + subject + ": there is no terminal",
                     "pass it with --password-stdin or --password-fd N, or set password-command in .pash.conf");
}

} // namespace

UnlockChain::UnlockChain(console::Console& console, std::chrono::milliseconds lockTimeout) noexcept
    : _console(console), _lockTimeout(lockTimeout)
{
}

void UnlockChain::Add(std::unique_ptr<PasswordSource> source)
{
    _sources.push_back(std::move(source));
}

std::chrono::milliseconds UnlockChain::LockTimeout() const noexcept
{
    return _lockTimeout;
}

std::vector<PasswordSource*> UnlockChain::Candidates(PasswordPurpose purpose) const
{
    std::vector<PasswordSource*> candidates;
    const bool anyExplicit =
        std::any_of(_sources.begin(), _sources.end(), [](const auto& source) { return source->Explicit(); });
    for (const auto& source : _sources)
    {
        if (source->Supports(purpose) && (!anyExplicit || source->Explicit()))
        {
            candidates.push_back(source.get());
        }
    }
    return candidates;
}

OpenedVault UnlockChain::Open(const core::VaultStore& store, core::LockMode mode, std::string_view profile,
                              PasswordPurpose purpose)
{
    if (!store.Exists())
    {
        throw core::NotFound("profile " + Quote(profile) + " has no vault");
    }

    // The lock is taken once there is a password, and goes with a wrong one, before anyone is asked again.
    return TryEach(_console, Candidates(purpose), { profile, purpose }, Quote(profile),
                   [&](algo::SecureString& password) {
                       core::FileLock lock = store.Lock(mode, _lockTimeout);
                       std::optional<console::Spinner> spinner;
                       if (_console.ErrIsTerminal())
                       {
                           spinner.emplace(_console, "Unlocking " + Quote(profile));
                       }
                       core::UnlockedVault vault = store.Open(lock, password);
                       password.Clear();
                       if (spinner)
                       {
                           spinner->Stop();
                       }
                       return OpenedVault{ std::move(lock), std::move(vault) };
                   });
}

OpenedCopy UnlockChain::OpenCopy(std::span<const std::byte> file, std::string_view profile, std::string_view origin,
                                 const core::UnlockedVault& current)
{
    const std::string subject = Quote(profile) + " on " + std::string(origin);
    return TryEach(_console, Candidates(PasswordPurpose::Copy), { profile, PasswordPurpose::Copy, 1, origin }, subject,
                   [&](algo::SecureString& password) {
                       std::optional<console::Spinner> spinner;
                       if (_console.ErrIsTerminal())
                       {
                           spinner.emplace(_console, "Opening " + subject);
                       }
                       core::UnlockedVault copy = core::VaultStore::OpenBytes(file, password);
                       const bool currentPassword = current.HasPassword(password);
                       password.Clear();
                       if (spinner)
                       {
                           spinner->Stop();
                       }
                       return OpenedCopy{ std::move(copy), currentPassword };
                   });
}

algo::SecureString UnlockChain::NewPassword(std::string_view profile)
{
    const std::string tooShort =
        "the master password needs at least " + std::to_string(kMinPasswordLength) + " characters";
    for (PasswordSource* source : Candidates(PasswordPurpose::NewPassword))
    {
        for (int attempt = 1; attempt <= source->Attempts(); ++attempt)
        {
            std::optional<algo::SecureString> password =
                source->Take({ profile, PasswordPurpose::NewPassword, attempt });
            if (!password)
            {
                if (source->Explicit())
                {
                    throw sdk::Error(sdk::ExitCode::NeedsInteraction, "no new password on " + source->Describe());
                }
                break;
            }
            if (!console::IsValidUtf8(password->View()))
            {
                throw sdk::Error(sdk::ExitCode::Error, "the master password is not valid UTF-8");
            }
            if (CountCodepoints(password->View()) >= kMinPasswordLength)
            {
                return std::move(*password);
            }
            password->Clear();
            if (source->Explicit() || attempt == source->Attempts())
            {
                throw sdk::Error(sdk::ExitCode::Error, tooShort);
            }
            Notice(_console, tooShort + ", try again");
        }
    }
    throw sdk::Error(sdk::ExitCode::NeedsInteraction,
                     "cannot ask for a new master password for " + Quote(profile) + ": there is no terminal",
                     "pass it with --password-stdin or --password-fd N");
}

} // namespace pash::shell
