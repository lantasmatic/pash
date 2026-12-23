/**
 * @file CommandTest.h
 * @brief A real shell in-process, with the bundled plugins of the build tree: what each plugin's tests run against.
 */

#pragma once

#include "shell/ShellTest.h"

#include "console/FakeTerminal.h"

#include "DispatchMode.h"
#include "SessionImpl.h"
#include "Shell.h"
#include "platform/Platform.h"

#include <pash/core/Vault.h>
#include <pash/sdk/Error.h>
#include <pash/sdk/ExitCode.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace pash::shell::test
{

/**
 * @brief How a CommandFixture's console looks.
 */
struct CommandOptions
{
    bool terminal = true;                   ///< A controlling terminal exists, for prompts and confirmations.
    bool outIsTerminal = false;             ///< Out() is the terminal: output is laid out for a person.
    std::uint16_t columns = 80;             ///< The terminal's width.
    std::vector<std::string> globalOptions; ///< More options before the command, e.g. `--color always`.
    bool createProfile = true;              ///< Start with the profile alice; false for an empty data home.
    std::vector<std::string> passwords{};   ///< What each password request gets, in order; empty: "password1" always.
};

/**
 * @brief Standard input as commands read it (`--stdin`): lines a test adds before running a command.
 */
struct ScriptedInput
{
    std::shared_ptr<std::deque<std::string>> lines = std::make_shared<std::deque<std::string>>();

    ShellHooks Into(ShellHooks hooks) const
    {
        hooks.input = [lines = lines](console::SecretSink& out) {
            out.Clear();
            if (lines->empty())
            {
                return false;
            }
            out.Append(lines->front());
            lines->pop_front();
            return true;
        };
        return hooks;
    }
};

/**
 * @brief The programs commands run (Services::RunProcess()): the real ones, but git never sees the user's own
 * configuration, credential helpers or identity, and never asks for a password. A test may put a stand-in in their
 * place.
 */
struct Programs
{
    std::filesystem::path gitConfig; ///< GIT_CONFIG_GLOBAL; it need not exist.
    std::shared_ptr<platform::Spawner> standIn = std::make_shared<platform::Spawner>();

    /// The isolated environment, for a test's own calls of git too.
    static void Isolate(platform::SpawnSpec& spec, const std::filesystem::path& gitConfig)
    {
        spec.environment.emplace_back("GIT_CONFIG_GLOBAL", gitConfig.string());
        spec.environment.emplace_back("GIT_CONFIG_NOSYSTEM", "1");
        spec.environment.emplace_back("GIT_TERMINAL_PROMPT", "0");
        for (const char* name : { "GIT_ASKPASS", "SSH_ASKPASS", "GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL",
                                  "GIT_COMMITTER_NAME", "GIT_COMMITTER_EMAIL", "EMAIL" })
        {
            spec.unsetEnvironment.emplace_back(name);
        }
    }

    ShellHooks Into(ShellHooks hooks) const
    {
        hooks.spawn = [config = gitConfig, standIn = standIn](const platform::SpawnSpec& spec) {
            if (*standIn)
            {
                return (*standIn)(spec);
            }
            platform::SpawnSpec isolated = spec;
            Isolate(isolated, config);
            return platform::Spawn(isolated);
        };
        return hooks;
    }
};

/**
 * @brief The profile alice (password "password1") with a vault filled by the test, in a shell that loads the bundled
 * plugins and has a fake clipboard. Its passwords come from a scripted, explicit source, as with --password-stdin.
 */
struct CommandFixture
{
    explicit CommandFixture(const std::function<void(core::Vault&)>& fill = {}, CommandOptions options = {})
        : fake({ options.columns, 50 }, false, options.terminal, options.outIsTerminal),
          shell(fake.console, home.WithUserHome(programs.Into(input.Into(clipboard.Hooks(PASH_BUNDLED_PLUGIN_DIR)))))
    {
        if (options.createProfile)
        {
            home.CreateProfile("alice", "password1", fill);
        }
        std::vector<std::string> args = { "pash", "--home", home.dir.Path().string(), "--color", "never" };
        args.insert(args.end(), options.globalOptions.begin(), options.globalOptions.end());
        std::vector<char*> argv;
        for (std::string& arg : args)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        REQUIRE_FALSE(shell.Initialize(static_cast<int>(args.size()), argv.data()));
        // One-shot dispatches forget the key, so each one that unlocks takes a password.
        source = &AddScripted(
            shell.Unlock(), options.passwords.empty() ? std::vector<std::string>(100, "password1") : options.passwords,
            true);
    }

    /**
     * @brief Run a command as `pash COMMAND ARGS...` would.
     */
    sdk::ExitCode Run(std::vector<std::string> args)
    {
        shell.GetSession().SetInteractive(false);
        return shell.GetDispatcher().Dispatch(args, DispatchMode::OneShot());
    }

    /**
     * @brief Run a command as a line of the interactive shell.
     */
    sdk::ExitCode Repl(std::string command)
    {
        shell.GetSession().SetInteractive(true);
        std::vector<std::string> args;
        try
        {
            args = Tokenize(command, shell.GetSession().LineExpansions());
        }
        catch (const sdk::Error& e)
        {
            shell.GetDispatcher().Report({}, e.what(), e.Hint());
            return sdk::ExitCode::Usage;
        }
        return shell.GetDispatcher().Dispatch(args, DispatchMode::Repl());
    }

    /**
     * @brief Run a command as a line of a nested shell scoped to an entry (Services::RunNested()).
     */
    sdk::ExitCode Nested(const core::VaultPath& scope, std::vector<std::string> args)
    {
        SessionImpl& session = shell.GetSession();
        session.SetInteractive(true);
        session.SetScope(scope);
        const sdk::ExitCode code =
            shell.GetDispatcher().Dispatch(args, DispatchMode::Nested(sdk::CommandFlag::EntryScoped));
        session.SetScope(std::nullopt);
        return code;
    }

    /// The keys the user will type at the terminal.
    console::test::FakeTerminal& Keys()
    {
        return fake.Fake();
    }

    std::string Out() const
    {
        return fake.out.str();
    }

    std::string Err() const
    {
        return fake.err.str();
    }

    void ClearOutput()
    {
        fake.out.str({});
        fake.err.str({});
    }

    /// The vault as saved on disk.
    core::Vault OnDisk() const
    {
        const core::VaultStore store = home.profiles.StoreFor("alice");
        const core::FileLock lock = store.Lock(core::LockMode::Shared, kShortLockTimeout);
        core::UnlockedVault vault = store.Open(lock, algo::SecureString("password1"));
        return vault.GetVault();
    }

    ClipboardFixture clipboard;
    ScriptedInput input;
    TestHome home;
    Programs programs{ home.dir / "gitconfig" };
    console::test::FakeConsole fake;
    Shell shell;
    ScriptedSource* source = nullptr;
};

/**
 * @brief A small vault most command tests share.
 * @code
 * /home/mail          user=me, pin=1234 (sensitive)
 * /work/github        user=tony, password=hunter2 (sensitive), notes=two lines
 * /work/gitlab        user=tony
 * /work/my entry      url=https://example.com
 * /work/old/          (empty group)
 * @endcode
 */
inline void FillVault(core::Vault& v)
{
    v.CreateEntry(core::VaultPath::Parse("/home/mail"));
    v.SetField(core::VaultPath::Parse("/home/mail"), "user", "me");
    v.SetField(core::VaultPath::Parse("/home/mail"), "pin", "1234");
    v.CreateEntry(core::VaultPath::Parse("/work/github"));
    v.SetField(core::VaultPath::Parse("/work/github"), "user", "tony");
    v.SetField(core::VaultPath::Parse("/work/github"), "password", "hunter2");
    v.SetField(core::VaultPath::Parse("/work/github"), "notes", "line one\nline two");
    v.CreateEntry(core::VaultPath::Parse("/work/gitlab"));
    v.SetField(core::VaultPath::Parse("/work/gitlab"), "user", "tony");
    v.CreateEntry(core::VaultPath::Parse("/work/my entry"));
    v.SetField(core::VaultPath::Parse("/work/my entry"), "url", "https://example.com");
    v.CreateGroup(core::VaultPath::Parse("/work/old"));
}

} // namespace pash::shell::test
