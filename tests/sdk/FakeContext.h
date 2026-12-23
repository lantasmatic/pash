/**
 * @file FakeContext.h
 * @brief A minimal sdk::Context for testing commands and SDK helpers without the shell.
 */

#pragma once

#include <pash/console/Secret.h>
#include <pash/core/Vault.h>
#include <pash/core/VaultPath.h>
#include <pash/sdk/Context.h>
#include <pash/sdk/Error.h>

#include <array>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pash::sdk::test
{

class FakeSession final : public Session
{
public:
    bool interactive = false;
    core::VaultPath cwd;
    core::VaultPath previous;
    std::optional<core::VaultPath> scope;
    std::vector<core::VaultPath> results;
    std::array<std::optional<std::string>, kResultCount> values;

    bool IsInteractive() const override
    {
        return interactive;
    }

    const core::VaultPath& Cwd() const override
    {
        return cwd;
    }

    const core::VaultPath& PreviousCwd() const override
    {
        return previous;
    }

    void SetCwd(const core::VaultPath& path) override
    {
        previous = std::exchange(cwd, path);
    }

    core::VaultPath Resolve(std::string_view userPath) const override
    {
        return core::VaultPath::Parse(userPath, cwd);
    }

    std::optional<core::VaultPath> Scope() const override
    {
        return scope;
    }

    void SetPathResults(std::vector<core::VaultPath> paths) override
    {
        results = std::move(paths);
    }

    void SetValueResults(std::span<const std::string_view> given) override
    {
        for (std::size_t i = 0; i < given.size() && i < values.size(); ++i)
        {
            SetValueResult(i, given[i]);
        }
    }

    void SetValueResult(std::size_t index, std::optional<std::string_view> value) override
    {
        values.at(index) = value;
    }

    bool lockRequested = false;

    void RequestLock() override
    {
        lockRequested = true;
    }
};

class FakeServices final : public Services
{
public:
    std::deque<std::string> input; ///< The lines of standard input.

    /// Stands in for every program; empty means none can be run.
    std::function<ProcessResult(const ProcessSpec&)> process;

    std::string deviceName = "test-device";

    Clipboard& GetClipboard() override
    {
        throw Error(ExitCode::Error, "no clipboard in tests");
    }

    ExitCode RunNested(const NestedShellSpec&) override
    {
        throw Error(ExitCode::Error, "no nested shells in tests");
    }

    bool ReadInputLine(console::SecretSink& out) override
    {
        out.Clear();
        if (input.empty())
        {
            return false;
        }
        out.Append(input.front());
        input.pop_front();
        return true;
    }

    void ReadInput(console::SecretSink& out, std::size_t limit) override
    {
        out.Clear();
        for (bool first = true; !input.empty(); first = false)
        {
            if (!first)
            {
                out.Append("\n");
            }
            out.Append(input.front());
            input.pop_front();
        }
        if (out.Size() > limit)
        {
            out.Clear();
            throw Error(ExitCode::Error, "the input is too long");
        }
    }

    std::unique_ptr<ProfileDraft> DraftProfile(std::string_view) override
    {
        throw Error(ExitCode::Error, "no new profiles in tests");
    }

    std::string DeviceName() override
    {
        return deviceName;
    }

    std::optional<std::filesystem::path> FindProgram(std::string_view name) override
    {
        if (!process)
        {
            return std::nullopt;
        }
        return std::filesystem::path("/fake/bin") / std::string(name);
    }

    ProcessResult RunProcess(const ProcessSpec& spec) override
    {
        if (!process)
        {
            throw Error(ExitCode::Error, "no programs in tests");
        }
        return process(spec);
    }
};

/**
 * @brief Grants `granted`, writes to string streams, and serves `vault` at Read and Write.
 */
class FakeContext final : public Context
{
public:
    explicit FakeContext(Access granted = Access::None) : _console(_out, _err), _granted(granted)
    {
    }

    FakeSession session;
    FakeServices services;
    ProfileInfo profile{ "tester", "/nonexistent/tester", "/nonexistent/tester/pash.db" };
    core::Vault vault;
    bool yes = false;
    std::map<std::string, std::string, std::less<>> settings; ///< The plugin settings of .pash.conf.
    std::optional<std::chrono::milliseconds> idleTimeout;     ///< Auto-lock, as IdleTimeout() reports it.

    /// Stands in for opening copies of the vault; empty means none can be opened.
    std::function<VaultCopy(std::span<const std::byte>, std::string_view)> copies;
    std::vector<std::function<void()>> afterSave; ///< What AfterSave() was given, for the test to run.

    Access Granted() const override
    {
        return _granted;
    }

    console::Console& GetConsole() override
    {
        return _console;
    }

    Session& GetSession() override
    {
        return session;
    }

    Services& GetServices() override
    {
        return services;
    }

    const ProfileInfo& GetProfile() override
    {
        Need(Access::Profile);
        return profile;
    }

    const core::Vault& GetVault() override
    {
        Need(Access::Read);
        return vault;
    }

    core::Vault& EditVault() override
    {
        Need(Access::Write);
        return vault;
    }

    bool Confirm(std::string_view) override
    {
        if (!yes)
        {
            throw Error(ExitCode::NeedsInteraction, "confirmation needed", "pass --yes");
        }
        return true;
    }

    std::optional<std::string> Setting(std::string_view key) const override
    {
        const auto found = settings.find(key);
        return found == settings.end() ? std::nullopt : std::optional<std::string>(found->second);
    }

    std::optional<std::chrono::milliseconds> IdleTimeout() const override
    {
        return idleTimeout;
    }

    VaultCopy OpenVaultCopy(std::span<const std::byte> file, std::string_view origin) override
    {
        Need(Access::Read);
        if (!copies)
        {
            throw Error(ExitCode::Error, "no copies of the vault in tests");
        }
        return copies(file, origin);
    }

    void AfterSave(std::function<void()> action) override
    {
        Need(Access::Write);
        afterSave.push_back(std::move(action));
    }

    std::string Output() const
    {
        return _out.str();
    }

    std::string Errors() const
    {
        return _err.str();
    }

private:
    void Need(Access level) const
    {
        if (_granted < level)
        {
            throw AccessDenied(_granted, level);
        }
    }

    std::ostringstream _out;
    std::ostringstream _err;
    console::Console _console;
    Access _granted;
};

} // namespace pash::sdk::test
