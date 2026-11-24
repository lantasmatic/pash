// cd and pwd: the current group of the interactive shell.

#include "builtins/Commands.h"

#include <pash/core/Vault.h>
#include <pash/sdk/sdk.h>

#include <ostream>

namespace pash::shell::builtins
{

using sdk::ExitCode;

// ---------- cd

CdCommand::CdCommand()
    : BuiltinCommand("cd", category::Navigation, "Change the current group", {}, sdk::Access::Read,
                     sdk::CommandFlag::ReplOnly)
{
}

void CdCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("group", "Group to go to; '-' for the previous one, nothing for the root")
        .Kind(sdk::ValueKind::Group);
}

ExitCode CdCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    sdk::Session& session = ctx.GetSession();
    const auto target = args.Get("group");
    const bool previous = target == "-";
    const core::VaultPath path = !target    ? core::VaultPath()
                                 : previous ? session.PreviousCwd()
                                            : session.Resolve(*target);
    (void)ctx.GetVault().GetGroup(path); // throws if it is missing or an entry
    session.SetCwd(path);
    if (previous)
    {
        ctx.GetConsole().Out() << path.ToString() << '\n'; // like a POSIX shell, say where `cd -` went
    }
    return ExitCode::Ok;
}

// ---------- pwd

PwdCommand::PwdCommand()
    : BuiltinCommand("pwd", category::Navigation, "Show the current group", {}, sdk::Access::None,
                     sdk::CommandFlag::ReplOnly)
{
}

ExitCode PwdCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    ctx.GetConsole().Out() << ctx.GetSession().Cwd().ToString() << '\n';
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
