#pragma once

#include <pash/sdk/sdk.h>

namespace pash::plugins::git
{

/**
 * @brief `git ARGS...`: run git in the profile directory to sync the encrypted vault (ARCHITECTURE.md §12.2).
 * @details Works on the encrypted files only, so it needs a profile but never unlocks the vault.
 */
class GitCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override;

    void Define(sdk::ArgSpec& spec) const override;

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;

private:
    sdk::CommandInfo _info{
        .name = "git",
        .summary = "Run git in the profile directory to sync the encrypted vault",
        .category = "Sync",
        .aliases = {},
        .access = sdk::Access::Profile,
        .flags = sdk::CommandFlag::ModifiesFiles,
    };
};

class GitPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override;

    void Register(sdk::Registrar& registrar) override;

private:
    GitCommand _command;
};

} // namespace pash::plugins::git
