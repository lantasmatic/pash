#include "builtins/Builtins.h"

#include "ContextImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/sdk/sdk.h>

#include <ostream>
#include <utility>

namespace pash::shell::builtins
{

BuiltinCommand::BuiltinCommand(std::string name, std::string_view category, std::string summary,
                               std::vector<std::string> aliases, sdk::Access access, std::uint32_t flags)
    : _info{ .name = std::move(name),
             .summary = std::move(summary),
             .category = std::string(category),
             .aliases = std::move(aliases),
             .access = access,
             .flags = flags }
{
}

BuiltinCommand::~BuiltinCommand() = default;

const sdk::CommandInfo& BuiltinCommand::Info() const
{
    return _info;
}

void Notice(sdk::Context& ctx, std::string_view message)
{
    if (ContextImpl::From(ctx).GetShell().Options().quiet)
    {
        return;
    }
    ctx.GetConsole().Err() << console::Styled{ "pash:", console::styles::Hint } << ' ' << message << '\n';
}

namespace
{

class BuiltinsPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "builtins", PASH_VERSION, "Commands built into pash" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        for (const sdk::Command* command : std::initializer_list<const sdk::Command*>{
                 &_completion, &_help,   &_version, &_issue,   &_update, &_plugins, &_config,
                 &_profile,    &_passwd, &_cd,      &_pwd,     &_clip,   &_set,     &_unset,
                 &_exit,       &_clear,  &_flush,   &_history, &_lock,   &_unlock,  &_pash })
        {
            registrar.Add(*command);
        }
    }

private:
    CompletionCommand _completion;
    HelpCommand _help;
    VersionCommand _version;
    IssueCommand _issue;
    UpdateCommand _update;
    PluginsCommand _plugins;
    ConfigCommand _config;
    ProfileCommand _profile;
    PasswdCommand _passwd;
    CdCommand _cd;
    PwdCommand _pwd;
    ClipCommand _clip;
    SetCommand _set;
    UnsetCommand _unset;
    ExitCommand _exit;
    ClearCommand _clear;
    FlushCommand _flush;
    HistoryCommand _history;
    LockCommand _lock;
    UnlockCommand _unlock;
    PashCommand _pash;
};

} // namespace

cloader::Loadable* NewInstance(void* args)
{
    auto* handshake = static_cast<sdk::PashHandshake*>(args);
    if (!sdk::detail::Accept(handshake))
    {
        return nullptr;
    }
    sdk::Plugin* plugin = new BuiltinsPlugin();
    handshake->outPlugin = plugin;
    return plugin;
}

} // namespace pash::shell::builtins
