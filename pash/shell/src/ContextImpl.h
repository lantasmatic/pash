/**
 * @file ContextImpl.h
 * @brief The shell's implementation of sdk::Context.
 */

#pragma once

#include <pash/sdk/Context.h>

#include <string_view>

namespace pash::shell
{

class Shell;

class ContextImpl final : public sdk::Context
{
public:
    ContextImpl(Shell& shell, console::Console& console, sdk::Access granted) noexcept;
    ~ContextImpl() override;

    sdk::Access Granted() const override;

    console::Console& GetConsole() override;

    sdk::Session& GetSession() override;

    sdk::Services& GetServices() override;

    const sdk::ProfileInfo& GetProfile() override;

    const core::Vault& GetVault() override;

    core::Vault& EditVault() override;

    bool Confirm(std::string_view question) override;

    /**
     * @brief The shell itself. For built-in commands only; plugins never see it.
     */
    Shell& GetShell() const noexcept;

    /**
     * @brief Recover the implementation from the interface. Safe because the shell is the only implementer of
     * sdk::Context, and only host code (the built-ins) calls this.
     */
    static ContextImpl& From(sdk::Context& context) noexcept;

private:
    Shell& _shell;
    console::Console& _console;
    sdk::Access _granted;
};

} // namespace pash::shell
