/**
 * @file Commands.h
 * @brief The built-in commands (ARCHITECTURE.md §12.1). Internal to the built-ins plugin.
 */

#pragma once

#include <pash/sdk/sdk.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell::builtins
{

namespace category = sdk::category;

/// The order of the headings in `help`. Other categories follow, alphabetically.
inline constexpr std::array<std::string_view, 5> kCategoryOrder = { category::Navigation, category::Entries,
                                                                    category::Secrets, category::Profiles,
                                                                    category::Shell };

/**
 * @brief A built-in command: its info is fixed at construction.
 */
class BuiltinCommand : public sdk::Command
{
public:
    BuiltinCommand(std::string name, std::string_view category, std::string summary, std::vector<std::string> aliases,
                   sdk::Access access = sdk::Access::None, std::uint32_t flags = 0);
    ~BuiltinCommand() override;

    const sdk::CommandInfo& Info() const override;

private:
    sdk::CommandInfo _info;
};

class CompletionCommand final : public BuiltinCommand
{
public:
    CompletionCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Info.cpp

class HelpCommand final : public BuiltinCommand
{
public:
    HelpCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class VersionCommand final : public BuiltinCommand
{
public:
    VersionCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class IssueCommand final : public BuiltinCommand
{
public:
    IssueCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class PluginsCommand final : public BuiltinCommand
{
public:
    PluginsCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Update.cpp

class UpdateCommand final : public BuiltinCommand
{
public:
    UpdateCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Profile.cpp

/**
 * @brief `profile list|create|info|delete|rename|passwd|use`.
 * @details The dispatcher sees Access::None: most subcommands name a profile other than the current one, so they
 * drive the profile store and the unlock chain themselves, never holding a lock while asking the user anything.
 */
class ProfileCommand final : public BuiltinCommand
{
public:
    ProfileCommand();
    void Define(sdk::ArgSpec& spec) const override;
    std::uint32_t Flags(const sdk::Arguments& args) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

/**
 * @brief `passwd [--rehash]`: the same as `profile passwd`, under the name everyone knows.
 */
class PasswdCommand final : public BuiltinCommand
{
public:
    PasswdCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Repl.cpp

class ExitCommand final : public BuiltinCommand
{
public:
    ExitCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class ClearCommand final : public BuiltinCommand
{
public:
    ClearCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class HistoryCommand final : public BuiltinCommand
{
public:
    HistoryCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

/**
 * @brief `flush`: wipe the results `$0`..`$9`, which may hold passwords from `generate`.
 */
class FlushCommand final : public BuiltinCommand
{
public:
    FlushCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class LockCommand final : public BuiltinCommand
{
public:
    LockCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class UnlockCommand final : public BuiltinCommand
{
public:
    UnlockCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Navigation.cpp

class CdCommand final : public BuiltinCommand
{
public:
    CdCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class PwdCommand final : public BuiltinCommand
{
public:
    PwdCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Variables.cpp

class SetCommand final : public BuiltinCommand
{
public:
    SetCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

class UnsetCommand final : public BuiltinCommand
{
public:
    UnsetCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Config.cpp

/**
 * @brief `config [KEY [VALUE]]`, `config --unset KEY`, `config --path`, `config --home`.
 */
class ConfigCommand final : public BuiltinCommand
{
public:
    ConfigCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- Clip.cpp

/**
 * @brief `clip TEXT`, `clip --entry ENTRY [--field FIELD]`, `clip --clear`.
 */
class ClipCommand final : public BuiltinCommand
{
public:
    ClipCommand();
    void Define(sdk::ArgSpec& spec) const override;
    sdk::Access Required(const sdk::Arguments& args) const override;
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

// ---------- EasterEgg.cpp

/**
 * @brief `pash`: the easter egg of PassBashPro, the PassBash logo full screen in a moving rainbow until a key is
 * pressed. Hidden from `help`.
 */
class PashCommand final : public BuiltinCommand
{
public:
    PashCommand();
    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override;
};

/**
 * @brief Print a notice ("pash: ...") on stderr, unless -q was given.
 */
void Notice(sdk::Context& ctx, std::string_view message);

} // namespace pash::shell::builtins
