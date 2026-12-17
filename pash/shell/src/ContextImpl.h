/**
 * @file ContextImpl.h
 * @brief The shell's implementation of sdk::Context: exactly the access one dispatch was granted.
 */

#pragma once

#include "DispatchMode.h"
#include "ServicesImpl.h"
#include "SessionImpl.h"

#include <pash/sdk/Context.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

class Shell;

class ContextImpl final : public sdk::Context
{
public:
    /**
     * @param console The terminal to draw and read on.
     * @param session The session: profile, vault and lock.
     * @param services The host services the context exposes.
     * @param grant What the session resolved for this dispatch. Must outlive the context.
     * @param assumeYes `--yes` was given.
     * @param mode How the command line arrived, for commands that behave differently in the REPL (`help`).
     * @param shell The shell, for the built-in commands; null in tests that run only plugin-style commands.
     */
    ContextImpl(console::Console& console, SessionImpl& session, ServicesImpl& services, Grant& grant, bool assumeYes,
                DispatchMode mode, Shell* shell) noexcept;
    ~ContextImpl() override;

    ContextImpl(const ContextImpl&) = delete;
    ContextImpl& operator=(const ContextImpl&) = delete;

    sdk::Access Granted() const override;

    console::Console& GetConsole() override;

    sdk::Session& GetSession() override;

    sdk::Services& GetServices() override;

    const sdk::ProfileInfo& GetProfile() override;

    const core::Vault& GetVault() override;

    core::Vault& EditVault() override;

    bool Confirm(std::string_view question) override;

    std::optional<std::string> Setting(std::string_view key) const override;

    std::optional<std::chrono::milliseconds> IdleTimeout() const override;

    sdk::VaultCopy OpenVaultCopy(std::span<const std::byte> file, std::string_view origin) override;

    void AfterSave(std::function<void()> action) override;

    /**
     * @brief The dispatcher's part of AfterSave(): run the actions, once the vault is saved. From here on EditVault()
     * throws.
     */
    void RunAfterSave();

    // ---------- for host code (the built-ins); plugins never see these

    /**
     * @throws std::logic_error If the context was made without a shell.
     */
    Shell& GetShell() const;

    SessionImpl& GetSessionImpl() noexcept;

    Grant& GetGrant() noexcept;

    bool AssumeYes() const noexcept;

    DispatchMode Mode() const noexcept;

    /**
     * @brief Recover the implementation from the interface. Safe because the shell is the only implementer of
     * sdk::Context, and only host code (the built-ins) calls this.
     */
    static ContextImpl& From(sdk::Context& context) noexcept;

private:
    /**
     * @brief The services as this context hands them out: RunNested() first releases this dispatch's lock.
     */
    class ScopedServices final : public sdk::Services
    {
    public:
        explicit ScopedServices(ContextImpl& context) noexcept;
        ~ScopedServices() override;

        sdk::Clipboard& GetClipboard() override;
        sdk::ExitCode RunNested(const sdk::NestedShellSpec& spec) override;
        bool ReadInputLine(console::SecretSink& out) override;
        void ReadInput(console::SecretSink& out, std::size_t limit) override;
        std::unique_ptr<sdk::ProfileDraft> DraftProfile(std::string_view name) override;
        std::string DeviceName() override;
        std::optional<std::filesystem::path> FindProgram(std::string_view name) override;
        sdk::ProcessResult RunProcess(const sdk::ProcessSpec& spec) override;

    private:
        ContextImpl& _context;
    };

    void Need(sdk::Access level) const;

    core::UnlockedVault& Unlocked() const;

    console::Console& _console;
    SessionImpl& _session;
    ServicesImpl& _services;
    Grant& _grant;
    bool _assumeYes;
    DispatchMode _mode;
    Shell* _shell;
    bool _nested = false; ///< RunNested() was called: the vault may have been replaced since.
    bool _saved = false;  ///< RunAfterSave() was called: the vault must not change any more.
    std::vector<std::function<void()>> _afterSave;
    std::vector<OpenedCopy> _copies; ///< keys this dispatch opened copies with, for further copies
    ScopedServices _scopedServices;
};

} // namespace pash::shell
